// SPDX-License-Identifier: MIT
//
// ui: a window whose contents a client describes as a tree of widgets,
// through files (ui(4)), as acme's windows are: the client writes the scene
// (ctl), reads what the user did (event); ui keeps the widgets, their state
// (focus, text being edited, scrolling), lays them out, draws them.  The
// widgets are Masonry's (linebender), drawn with the GPU (vello on wgpu's
// Vulkan: gpu.rs) or, without one, on the processor (vello_cpu into the
// window through softbuffer; winit and softbuffer with their plan9
// backends): VESA, arm64 alike.  A client may be on another machine: the
// files are 9P, posted in /srv.
//
// usage: ui [-p] [-s srvname]	(default ui.$user.$pid; the name on stdout)
//	-p: on the processor, also with a GPU

mod allocs;
mod canvas;
mod fs;

#[global_allocator]
static ALLOC: allocs::Counting = allocs::Counting;
#[cfg(feature = "gpu")]
mod gpu;
mod image;
mod look;
mod menu;
mod scene;

use std::collections::{BTreeSet, HashMap};
use std::num::NonZeroU32;
use std::sync::{mpsc, Arc};

use winit::platform::plan9::WindowAttributesExtPlan9;
use winit::raw_window_handle::HasWindowHandle;
use masonry::app::{RenderRoot, RenderRootOptions, RenderRootSignal, VisualLayerKind, WindowSizePolicy};
use masonry::core::{CollectionWidget, ErasedAction, LayerType, NewWidget, TextEvent, Widget, WidgetId, WindowEvent};
use masonry::peniko::Blob;
use masonry::properties::{Background, BorderColor, BorderWidth, ContentColor, CornerRadius, Dimensions, Gap, ObjectFit, Padding};
use masonry::layout::Dim;
use masonry::core::{PropertySet, WidgetMut};
use masonry::core::keyboard::{Key, KeyState, NamedKey};
use masonry::peniko::color::{AlphaColor, Srgb};
use masonry::properties::types::CrossAxisAlignment;
use masonry::layout::Length;
use masonry::widgets::{
    Button, ButtonPress, Checkbox, CheckboxToggled, Flex, Label, Portal, ProgressBar, SizedBox, Slider,
    SliderMoved, TextAction, TextArea, TextInput, VirtualScroll, VirtualScrollAction, Image, Selector,
    SelectionChanged, Switch, SwitchToggled, Divider, Spinner, Grid, GridParams, GridTrackSize,
    Align, ZStack, ChildAlignment, IndexedStack, Split, Badge, Badged, BadgePlacement, CollapsePanel, Prose,
    RadioButton, RadioButtonSelected, RadioGroup, StepInput, Step, SplitPoint, Svg, InsertNewline, VariableLabel, Pagination,
    PageChanged,
};
use masonry::layout::UnitPoint;
use masonry::kurbo::Axis;
use masonry::peniko::{ImageAlphaType, ImageBrush, ImageData, ImageFormat};
use masonry_imaging::{Layer as ImagingLayer, PreparedFrame};
use imaging::render::{ImageBufferFormat, ImageBufferTarget, ImageRenderer};
use p9win::sys::{Fd, OREAD};
use ui_events_winit::{WindowEventReducer, WindowEventTranslation};
use winit::application::ApplicationHandler;
use winit::dpi::PhysicalSize;
use winit::event::WindowEvent as WinitWindowEvent;
use winit::event_loop::{ActiveEventLoop, ControlFlow, EventLoop, EventLoopProxy};
use winit::window::{Window, WindowId};

use fs::Fs;
use scene::{Kind, Scene, ROOT};

/// what comes to the window's loop from elsewhere
enum UserEvent {
    NineP(Vec<u8>), // a client's message
    Hangup,         // the clients' connection ended
    ClientGone,     // ui -c: the program that started it ended (its lifeline closed)
    Fonts,          // a window's other fonts are read (laterfonts)
    GpuRetry,       // a window on the processor since its GPU was lost: the GPU tried again
    WindowGone,     // the note hangup: wsys deleted ui's window, or wsys ends
}

/// UITIME=file: the start's phases appended to file, ms since main ("ui:
/// time 12.3 what"), the first frames' (where the start's time goes), and
/// each frame's allocations (allocs.rs);
/// a file, as ui's standard error is its window's (window(1) starts it)
static START: std::sync::OnceLock<(std::time::Instant, Option<std::sync::Mutex<std::fs::File>>)> = std::sync::OnceLock::new();

/// whether UITIME is set (the marks written)
pub fn timing() -> bool {
    mark_start().1.is_some()
}

fn mark_start() -> &'static (std::time::Instant, Option<std::sync::Mutex<std::fs::File>>) {
    START.get_or_init(|| {
        let f = std::env::var_os("UITIME")
            .and_then(|p| std::fs::OpenOptions::new().create(true).append(true).open(p).ok())
            .map(std::sync::Mutex::new);
        (std::time::Instant::now(), f)
    })
}

pub fn mark(what: &str) {
    let (t0, f) = mark_start();
    if let Some(f) = f {
        use std::io::Write;
        let line = format!("ui: time {:.1} {what}\n", t0.elapsed().as_secs_f64() * 1000.0);
        let _ = f.lock().map(|mut f| f.write_all(line.as_bytes()));
    }
}

/// the fonts of the system: /lib/font/ttf (Plan 9's fonts are files): the
/// theme's uifont first (the default face) with the rest of its family (the
/// files named as it up to the first '-': Inter-Bold beside Inter-Regular),
/// read at once; the others' paths, read later (they are fallbacks: reading
/// and registering all of them took ~115 ms of each start, 2026-11-20)
fn fonts(first: &str) -> (Vec<Blob<u8>>, Vec<std::path::PathBuf>) {
    let (now, later) = fontfiles(first);
    (now.iter().filter_map(|p| std::fs::read(p).ok()).map(blob).collect(), later)
}

/// fonts' files: the UI font's family, the others
fn fontfiles(first: &str) -> (Vec<std::path::PathBuf>, Vec<std::path::PathBuf>) {
    let mut names: Vec<std::path::PathBuf> = std::fs::read_dir("/lib/font/ttf")
        .map(|d| d.flatten().map(|e| e.path()).collect())
        .unwrap_or_default();
    names.retain(|p| {
        let ext = p.extension().and_then(|e| e.to_str()).unwrap_or("");
        ext.eq_ignore_ascii_case("ttf") || ext.eq_ignore_ascii_case("otf")
    });
    names.sort_by_key(|p| (p.to_str() != Some(first), p.clone()));
    let family = |p: &std::path::Path| {
        let stem = p.file_stem().and_then(|s| s.to_str()).unwrap_or("");
        stem.split('-').next().unwrap_or(stem).to_string()
    };
    let fam = names.first().map(|p| family(p));
    names.into_iter().partition(|p| Some(family(p)) == fam)
}

fn blob(b: Vec<u8>) -> Blob<u8> {
    Blob::new(Arc::new(b))
}

/// the other fonts read in a thread of their own, for the main loop to
/// register after the first frame (it hears of them by UserEvent::Fonts)
fn laterfonts(paths: Vec<std::path::PathBuf>, proxy: EventLoopProxy<UserEvent>) -> mpsc::Receiver<Vec<Blob<u8>>> {
    let (tx, rx) = mpsc::channel();
    std::thread::spawn(move || {
        let _ = tx.send(paths.iter().filter_map(|p| std::fs::read(p).ok()).map(blob).collect());
        let _ = proxy.send_event(UserEvent::Fonts);
    });
    rx
}

/// window g's other fonts registered, once they are read and its first frame
/// is shown; all of it laid out again (as on a theme change), so that text
/// that wanted one of them has it. Kept in kept for the windows made later
/// (read once: a dialog reads no font file)
fn registerlater(kept: &mut Option<Vec<Blob<u8>>>, g: &mut Gui) {
    if g.drawn.is_none() {
        return;
    }
    let Some(rx) = &g.later else { return };
    let Ok(fonts) = rx.try_recv() else { return };
    g.later = None;
    for b in &fonts {
        g.root.register_fonts(b.clone());
    }
    if kept.is_none() {
        *kept = Some(fonts);
    }
    let palette = look::Palette::from_theme(&desk::theme::current());
    g.root.set_default_properties(Arc::new(look::property_set(&palette)));
    g.window.request_redraw();
    mark("the other fonts registered");
}

/// the text of the label or text box at p in the window, if one is there:
/// searched down from the root through what holds p (Masonry's own search
/// skips labels, which take no pointer), the deepest
fn textat(root: &RenderRoot, p: (f64, f64)) -> Option<String> {
    // a text box's selection, if it has one; else the word at the point
    // (what is between blanks, as plumb(1) is given it), else all of it
    fn text(w: &masonry::core::WidgetRef<'_, dyn masonry::core::Widget>, pt: masonry::kurbo::Point) -> Option<String> {
        let at = w.ctx().window_transform().inverse() * pt;
        let (x, y) = (at.x as f32, at.y as f32);
        let (t, sel, b) = if let Some(l) = w.downcast::<masonry::widgets::Label>() {
            (l.inner().text().to_string(), 0..0, l.inner().byte_at(x, y))
        } else if let Some(a) = w.downcast::<masonry::widgets::TextArea<true>>() {
            let a = a.inner();
            (a.text().to_string(), a.selection_byte_range(), a.byte_at(x, y))
        } else {
            let a = w.downcast::<masonry::widgets::TextArea<false>>()?;
            let a = a.inner();
            (a.text().to_string(), a.selection_byte_range(), a.byte_at(x, y))
        };
        if !sel.is_empty() && t.get(sel.clone()).is_some() {
            return Some(t[sel].to_string());
        }
        Some(match b {
            Some(b) => word(&t, b).to_string(),
            None => t,
        })
    }
    fn down(w: masonry::core::WidgetRef<'_, dyn masonry::core::Widget>, pt: masonry::kurbo::Point) -> Option<String> {
        for c in w.children() {
            if c.ctx().bounding_box().contains(pt) {
                if let Some(t) = down(c, pt) {
                    return Some(t);
                }
            }
        }
        text(&w, pt)
    }
    let t = down(root.get_layer_root(0), masonry::kurbo::Point::new(p.0, p.1))?;
    let t = t.trim().to_string();
    (!t.is_empty() && t.len() <= 8192).then_some(t)
}

/// the word of t at byte b: the characters around it up to a blank (b on
/// a blank, or past the end: the one before it, as a click just after a word)
fn word(t: &str, b: usize) -> &str {
    let mut b = b.min(t.len());
    while !t.is_char_boundary(b) {
        b -= 1;
    }
    let blank = |c: char| c.is_whitespace();
    if t[b..].chars().next().is_none_or(blank) {
        match t[..b].chars().next_back() {
            Some(c) if !blank(c) => b -= c.len_utf8(),
            _ => return "",
        }
    }
    let s = t[..b].rfind(blank).map_or(0, |i| i + t[i..].chars().next().map_or(1, char::len_utf8));
    let e = t[b..].find(blank).map_or(t.len(), |i| b + i);
    &t[s..e]
}

/// text to the plumber (plumb(6)), from ui's directory
fn plumb(data: &str) {
    let wdir = std::env::current_dir().map(|d| d.to_string_lossy().into_owned()).unwrap_or_default();
    let msg = format!("ui\n\n{wdir}\ntext\n\n{}\n{data}", data.len());
    if let Ok(mut f) = std::fs::OpenOptions::new().write(true).open("/mnt/plumb/send") {
        use std::io::Write;
        let _ = f.write_all(msg.as_bytes());
    }
}

/// the scene's widgets: which node a widget is, which widget a node, the
/// children a row's, column's, scroll's or box's widget has (sync)
#[derive(Default)]
struct Ids {
    room: HashMap<String, WidgetId>, // each window's outermost widget, with its margin
    node: HashMap<WidgetId, String>,
    widget: HashMap<String, WidgetId>,
    shown: HashMap<String, Vec<String>>,
    // a list's children that have widgets: by index, the node and its widget
    active: HashMap<String, std::collections::BTreeMap<usize, (String, WidgetId)>>,
    // the background of a selectable list's picked child: the theme's menuhigh
    pick: Option<AlphaColor<Srgb>>,
}

impl Ids {
    /// node id's widget wid gone, and the widgets under it (the scene's nodes
    /// below it), unless the node has another widget meanwhile (moved)
    fn forget(&mut self, sc: &Scene, id: &str, wid: WidgetId) {
        if self.widget.get(id) != Some(&wid) {
            return;
        }
        let mut todo = vec![id.to_string()];
        while let Some(n) = todo.pop() {
            if let Some(w) = self.widget.remove(&n) {
                self.node.retain(|k, v| *k != w && *v != n);
            }
            self.shown.remove(&n);
            self.active.remove(&n);
            if let Some(node) = sc.nodes.get(&n) {
                todo.extend(node.children.iter().cloned());
            }
        }
    }
}

/// an image node's picture (nodes/id/image), none: a pixel one can see through
fn picture(sc: &Scene, id: &str) -> ImageBrush {
    let (w, h, px) = match sc.images.get(id) {
        Some(p) => (p.width, p.height, p.rgba.clone()),
        None => (1, 1, vec![0, 0, 0, 0]),
    };
    ImageBrush::from(ImageData {
        data: Blob::from(px),
        format: ImageFormat::Rgba8,
        alpha_type: ImageAlphaType::Alpha,
        width: w,
        height: h,
    })
}

/// a select's options: options a|b|c
fn options(n: &scene::Node) -> Vec<String> {
    n.prop("options").unwrap_or("").split('|').map(|s| s.trim().to_string()).filter(|s| !s.is_empty()).collect()
}

/// a grid's columns (default 2), and where its child i goes: row by row
fn gridcols(n: &scene::Node) -> usize {
    n.num("columns").map(|c| c as usize).filter(|c| *c > 0 && *c <= 64).unwrap_or(2)
}

fn gridpos(i: usize, cols: usize) -> GridParams {
    GridParams::new().with_pos((i % cols) as u16, (i / cols) as u16)
}

/// a colour: #rrggbb or #rrggbbaa
fn colour(s: &str) -> Option<AlphaColor<Srgb>> {
    let h = s.trim().strip_prefix('#')?;
    if !(h.len() == 6 || h.len() == 8) || !h.bytes().all(|c| c.is_ascii_hexdigit()) {
        return None;
    }
    let b = |i: usize| u8::from_str_radix(&h[i..i + 2], 16).unwrap_or(0);
    Some(AlphaColor::from_rgba8(b(0), b(2), b(4), if h.len() == 8 { b(6) } else { 255 }))
}

/// a node's look, any kind: background, border (colour), borderwidth, radius,
/// padding (pixels), color (a label's text, a divider's line)
fn styles(n: &scene::Node, (row, pick): Pick) -> PropertySet {
    let mut p = PropertySet::new();
    if row {
        p = p.with(Dimensions::new(Dim::Stretch, Dim::Auto));
    }
    if let Some(c) = n.prop("background").and_then(colour).or(pick) {
        p = p.with(Background::Color(c));
    }
    if let Some(c) = n.prop("border").and_then(colour) {
        p = p.with(BorderColor { color: c });
    }
    if let Some(w) = len(n.num("borderwidth")) {
        p = p.with(BorderWidth::all(w));
    }
    if let Some(r) = len(n.num("radius")) {
        p = p.with(CornerRadius::all(r));
    }
    if let Some(x) = len(n.num("padding")) {
        p = p.with(Padding::all(x));
    }
    if let Some(c) = n.prop("color").and_then(colour) {
        p = p.with(ContentColor::new(c));
    }
    if let Some(f) = objfit(n) {
        p = p.with(f);
    }
    p
}

/// an image's fit: how its picture fills its place (CSS's object-fit, and
/// width, height: as wide or as high as the place)
fn objfit(n: &scene::Node) -> Option<ObjectFit> {
    if n.kind != Kind::Image {
        return None;
    }
    Some(match n.prop("fit")? {
        "contain" => ObjectFit::Contain,
        "cover" => ObjectFit::Cover,
        "fill" => ObjectFit::Stretch,
        "none" => ObjectFit::None,
        "scaledown" => ObjectFit::ScaleDown,
        "width" => ObjectFit::FitWidth,
        "height" => ObjectFit::FitHeight,
        _ => return None,
    })
}

/// the look of a widget there already, as the node's keys say now (a key gone: the theme's)
fn restyle(w: &mut WidgetMut<'_, dyn Widget>, n: &scene::Node, (row, pick): Pick) {
    w.ctx.set_disabled(n.prop("disabled") == Some("1"));
    match objfit(n) {
        Some(f) => {
            w.insert_prop(f);
        }
        None => {
            w.remove_prop::<ObjectFit>();
        }
    }
    if row {
        w.insert_prop(Dimensions::new(Dim::Stretch, Dim::Auto));
    } else {
        w.remove_prop::<Dimensions>();
    }
    match n.prop("background").and_then(colour).or(pick) {
        Some(c) => {
            w.insert_prop(Background::Color(c));
        }
        None => {
            w.remove_prop::<Background>();
        }
    }
    match n.prop("border").and_then(colour) {
        Some(c) => {
            w.insert_prop(BorderColor { color: c });
        }
        None => {
            w.remove_prop::<BorderColor>();
        }
    }
    match len(n.num("borderwidth")) {
        Some(x) => {
            w.insert_prop(BorderWidth::all(x));
        }
        None => {
            w.remove_prop::<BorderWidth>();
        }
    }
    match len(n.num("radius")) {
        Some(x) => {
            w.insert_prop(CornerRadius::all(x));
        }
        None => {
            w.remove_prop::<CornerRadius>();
        }
    }
    match len(n.num("padding")) {
        Some(x) => {
            w.insert_prop(Padding::all(x));
        }
        None => {
            w.remove_prop::<Padding>();
        }
    }
    match n.prop("color").and_then(colour) {
        Some(c) => {
            w.insert_prop(ContentColor::new(c));
        }
        None => {
            w.remove_prop::<ContentColor>();
        }
    }
}

fn len(v: Option<f64>) -> Option<Length> {
    v.filter(|x| *x >= 0.0).map(Length::px)
}

/// a place in a box: align's words (center the default)
fn unitpoint(s: Option<&str>) -> UnitPoint {
    match s {
        Some("left") => UnitPoint::LEFT,
        Some("right") => UnitPoint::RIGHT,
        Some("top") => UnitPoint::TOP,
        Some("bottom") => UnitPoint::BOTTOM,
        Some("topleft") => UnitPoint::TOP_LEFT,
        Some("topright") => UnitPoint::TOP_RIGHT,
        Some("bottomleft") => UnitPoint::BOTTOM_LEFT,
        Some("bottomright") => UnitPoint::BOTTOM_RIGHT,
        _ => UnitPoint::CENTER,
    }
}

/// child i of node id as widgets, else an empty box (a kind that wants one)
fn nth(sc: &Scene, id: &str, i: usize, ids: &mut Ids) -> NewWidget<dyn Widget> {
    match sc.nodes[id].children.get(i) {
        Some(c) => build(sc, c, ids),
        None => NewWidget::new(SizedBox::empty()).erased(),
    }
}

/// an svg node's picture (written to nodes/id/image), else nothing to draw
fn svgtree(sc: &Scene, id: &str) -> Arc<resvg::usvg::Tree> {
    sc.svgs.get(id).cloned().unwrap_or_else(|| {
        let empty = r#"<svg xmlns="http://www.w3.org/2000/svg" width="1" height="1"/>"#;
        Arc::new(resvg::usvg::Tree::from_str(empty, &resvg::usvg::Options::default()).expect("an empty svg"))
    })
}

/// a stepper's numbers: value step min max (0 1 0 100 unless said)
fn stepnums(n: &scene::Node) -> (f64, f64, f64, f64) {
    let (lo, hi) = (n.num("min").unwrap_or(0.0), n.num("max").unwrap_or(100.0));
    let (lo, hi) = (lo.min(hi), hi.max(lo));
    (n.num("value").unwrap_or(lo).clamp(lo, hi), n.num("step").filter(|s| *s > 0.0).unwrap_or(1.0), lo, hi)
}

/// a slider's min and max, in order (Masonry's clamp panics for min > max)
fn range(a: f64, b: f64) -> (f64, f64) {
    (a.min(b), a.max(b))
}

/// the text props (ui(4)): font, fontsize, weight, italic
const TEXTPROPS: [&str; 4] = ["font", "fontsize", "weight", "italic"];

/// a node's text styles: font (families, as CSS's font-family: Go Mono,
/// Inter), fontsize (logical pixels), weight (1 to 1000), italic 1; each one
/// unset back to the theme's (keepweight: a varlabel's, which it animates)
fn textstyles(n: &scene::Node, keepweight: bool) -> Vec<masonry::core::StyleProperty> {
    use masonry::parley::style::{FontFamily, FontStyle, FontWeight};
    use masonry::core::StyleProperty as S;
    let mut v = vec![
        S::FontFamily(FontFamily::Source(n.prop("font").filter(|f| !f.is_empty()).unwrap_or("sans-serif").to_string().into())),
        S::FontSize(n.num("fontsize").filter(|z| *z > 0.0).map_or(masonry::theme::TEXT_SIZE_NORMAL, |z| z.min(1000.0) as f32)),
        S::FontStyle(if n.prop("italic") == Some("1") { FontStyle::Italic } else { FontStyle::Normal }),
    ];
    if !keepweight {
        v.push(S::FontWeight(FontWeight::new(n.num("weight").map_or(400.0, |w| w.clamp(1.0, 1000.0)) as f32)));
    }
    v
}

/// a node's text styles to its widget's text, of the kinds with text
fn styletext(w: &mut WidgetMut<'_, dyn Widget>, kind: Kind, n: &scene::Node) {
    macro_rules! set {
        ($t:ty, $m:expr, $keep:expr) => {
            for p in textstyles(n, $keep) {
                <$t>::insert_style(&mut $m, p);
            }
        };
    }
    match kind {
        Kind::Label => set!(Label, w.downcast::<Label>(), false),
        Kind::Button => {
            let mut b = w.downcast::<Button>();
            let mut c = Button::child_mut(&mut b);
            set!(Label, c.downcast::<Label>(), false);
        }
        Kind::CheckBox => {
            let mut c = w.downcast::<Checkbox>();
            set!(Label, Checkbox::label_mut(&mut c), false);
        }
        Kind::Radio => {
            let mut r = w.downcast::<RadioButton>();
            set!(Label, RadioButton::label_mut(&mut r), false);
        }
        Kind::VarLabel => {
            let mut v = w.downcast::<VariableLabel>();
            set!(Label, VariableLabel::label_mut(&mut v), true);
        }
        Kind::TextBox | Kind::TextArea => {
            let mut t = w.downcast::<TextInput>();
            set!(TextArea<true>, TextInput::text_mut(&mut t), false);
        }
        Kind::Prose => {
            let mut p = w.downcast::<Prose>();
            set!(TextArea<false>, Prose::text_mut(&mut p), false);
        }
        _ => {}
    }
}

/// a varlabel's weight, a font's (1 to 1000): finite as an f32 (1e40 was inf, AnimatedF32 asserts)
fn weight(n: &scene::Node) -> f32 {
    n.num("weight").unwrap_or(400.0).clamp(1.0, 1000.0) as f32
}

fn placement(s: Option<&str>) -> BadgePlacement {
    match s {
        Some("topleft") => BadgePlacement::TopLeft,
        Some("bottomleft") => BadgePlacement::BottomLeft,
        Some("bottomright") => BadgePlacement::BottomRight,
        _ => BadgePlacement::TopRight,
    }
}

/// a badge: its count (count), else its text
fn badge(n: &scene::Node, text: &str) -> NewWidget<dyn Widget> {
    match n.num("count") {
        Some(c) => NewWidget::new(Badge::count(c.max(0.0) as u32)).erased(),
        None => NewWidget::new(Badge::with_text(text.to_string())).erased(),
    }
}

/// a node as a row of a selectable list: whether it is one (it stretches
/// across the list) and, picked (the list's selected'th as laid out), the
/// background it has for that
type Pick = (bool, Option<AlphaColor<Srgb>>);

fn pickof(sc: &Scene, id: &str, ids: &Ids) -> Pick {
    let Some(p) = sc.nodes.get(id).and_then(|n| n.parent.as_deref()) else { return (false, None) };
    let Some(l) = sc.nodes.get(p).filter(|l| l.kind == Kind::List && l.prop("selectable") == Some("1")) else { return (false, None) };
    let picked = l.num("selected").is_some_and(|i| i >= 0.0 && laid(sc, p).get(i as usize).is_some_and(|c| c == id));
    (true, ids.pick.filter(|_| picked))
}

/// the backgrounds of list l's children that have widgets, as picked or not
fn restylekids(g: &mut Gui, sc: &Scene, ids: &Ids, l: &str) {
    for (c, cw) in ids.active.get(l).into_iter().flat_map(|a| a.values()) {
        let Some(n) = sc.nodes.get(c) else { continue };
        let pick = pickof(sc, c, ids);
        g.root.edit_widget(*cw, |mut w| restyle(&mut w, n, pick));
    }
}

/// what a secret text box shows for a character
const DOT: char = '•';

/// a dot for each character of t
fn dots(t: &str) -> String {
    t.chars().map(|_| DOT).collect()
}

/// what a text box shows of text: the text, or with secret 1 its dots
fn shown(n: &scene::Node, text: &str) -> String {
    if n.kind == Kind::TextBox && n.prop("secret") == Some("1") {
        dots(text)
    } else {
        text.to_string()
    }
}

/// a secret text box's text after an edit: old's dots became new, the
/// cursor at character c of it. What is after the cursor is old's end as it
/// was; what is before it from where new stops being old's dots is what was
/// typed or pasted; the dots in between were deleted (or replaced)
fn unmask(old: &str, new: &str, c: usize) -> String {
    let (o, n): (Vec<char>, Vec<char>) = (old.chars().collect(), new.chars().collect());
    let c = c.min(n.len());
    let suf = (n.len() - c).min(o.len());
    let pre = n[..c].iter().take_while(|&&x| x == DOT).count().min(o.len() - suf);
    o[..pre].iter().chain(&n[pre..c]).chain(&o[o.len() - suf..]).collect()
}

/// a node of the scene and what is under it as Masonry's widgets
fn build(sc: &Scene, id: &str, ids: &mut Ids) -> NewWidget<dyn Widget> {
    let n = &sc.nodes[id];
    let text = n.prop("text").unwrap_or("").to_string();
    // its children laid out (not its window nodes and menus)
    let kids = laid(sc, id);
    let w: NewWidget<dyn Widget> = match n.kind {
        Kind::Column | Kind::Row => {
            let mut f = if n.kind == Kind::Column { Flex::column() } else { Flex::row() };
            f = f.cross_axis_alignment(match n.prop("align") {
                Some("center") => CrossAxisAlignment::Center,
                Some("end") => CrossAxisAlignment::End,
                Some("stretch") => CrossAxisAlignment::Stretch,
                _ => CrossAxisAlignment::Start,
            });
            for c in &kids {
                let child = build(sc, c, ids);
                f = f.with(child, flex(sc, c));
            }
            ids.shown.insert(id.to_string(), kids);
            // gap: between the children (Masonry's Gap), else the theme's
            match len(n.num("gap")) {
                Some(g) => NewWidget::new(f).with_props(Gap::new(g)).erased(),
                None => NewWidget::new(f).erased(),
            }
        }
        Kind::Label => NewWidget::new(Label::new(text)).erased(),
        Kind::Button => NewWidget::new(Button::with_text(text)).erased(),
        Kind::TextBox => {
            // the actions come from the area inside: its id is the node's too
            let area = NewWidget::new(TextArea::new_editable(&shown(n, &text)).with_read_only(n.prop("readonly") == Some("1")));
            ids.node.insert(area.id(), id.to_string());
            let mut t = TextInput::from_text_area(area);
            if let Some(p) = n.prop("placeholder") {
                t = t.with_placeholder(p.to_string());
            }
            NewWidget::new(t).erased()
        }
        Kind::CheckBox => NewWidget::new(Checkbox::new(n.prop("checked") == Some("1"), text)).erased(),
        Kind::Progress => NewWidget::new(ProgressBar::new(n.num("value").map(|v| v.clamp(0.0, 1.0)))).erased(),
        Kind::Slider => {
            let (lo, hi) = range(n.num("min").unwrap_or(0.0), n.num("max").unwrap_or(1.0));
            let mut s = Slider::new(lo, hi, n.num("value").unwrap_or(lo).clamp(lo, hi));
            if let Some(st) = n.num("step").filter(|s| *s > 0.0) {
                s = s.with_step(st);
            }
            NewWidget::new(s).erased()
        }
        Kind::Scroll => {
            ids.shown.insert(id.to_string(), kids.clone());
            let inner = match kids.first() {
                Some(c) => build(sc, c, ids),
                None => NewWidget::new(Flex::column()).erased(),
            };
            NewWidget::new(Portal::new(inner)).erased()
        }
        Kind::Image => {
            let mut i = Image::new(picture(sc, id));
            if let Some(a) = n.prop("alt") {
                i = i.with_alt_text(a.to_string());
            }
            NewWidget::new(i).erased()
        }
        Kind::Select => {
            let opts = options(n);
            let sel = n.num("selected").map(|v| v as usize).unwrap_or(0).min(opts.len().saturating_sub(1));
            NewWidget::new(Selector::new(opts).with_selected_option(sel)).erased()
        }
        Kind::Switch => NewWidget::new(Switch::new(n.prop("checked") == Some("1"))).erased(),
        Kind::Divider => NewWidget::new(if n.prop("axis") == Some("vertical") { Divider::vertical() } else { Divider::horizontal() }).erased(),
        Kind::Spinner => NewWidget::new(Spinner::new()).erased(),
        Kind::Grid => {
            let cols = gridcols(n);
            let rows = kids.len().div_ceil(cols).max(1);
            let mut g = Grid::with_dimensions(cols, rows);
            for (i, c) in kids.iter().enumerate() {
                g = g.with(build(sc, c, ids), gridpos(i, cols));
            }
            ids.shown.insert(id.to_string(), kids.clone());
            NewWidget::new(g).erased()
        }
        Kind::List => {
            // no children yet: VirtualScroll asks for those it shows (fetch)
            ids.shown.insert(id.to_string(), kids.clone());
            ids.active.insert(id.to_string(), Default::default());
            NewWidget::new(VirtualScroll::new(0, kids.len())).erased()
        }
        Kind::Align => {
            ids.shown.insert(id.to_string(), kids.clone());
            NewWidget::new(Align::new(unitpoint(n.prop("align")), nth(sc, id, 0, ids))).erased()
        }
        Kind::ZStack => {
            ids.shown.insert(id.to_string(), kids.clone());
            let mut z = ZStack::new().with_alignment(unitpoint(n.prop("align")));
            for i in 0..kids.len() {
                z = z.with(nth(sc, id, i, ids), ChildAlignment::ParentAligned);
            }
            NewWidget::new(z).erased()
        }
        Kind::Stack => {
            ids.shown.insert(id.to_string(), kids.clone());
            let mut st = IndexedStack::new();
            for i in 0..kids.len() {
                st = st.with(nth(sc, id, i, ids));
            }
            let a = n.num("active").map_or(0, |a| a.max(0.0) as usize).min(kids.len().saturating_sub(1));
            NewWidget::new(st.with_active_child(a)).erased()
        }
        Kind::Split => {
            ids.shown.insert(id.to_string(), kids.clone());
            let (a, b) = (nth(sc, id, 0, ids), nth(sc, id, 1, ids));
            let axis = if n.prop("axis") == Some("vertical") { Axis::Vertical } else { Axis::Horizontal };
            let sp = Split::new(a, b)
                .split_axis(axis)
                .split_fraction(n.num("fraction").unwrap_or(0.5).clamp(0.0, 1.0))
                .draggable(n.prop("draggable") != Some("0"));
            NewWidget::new(sp).erased()
        }
        Kind::Badge => badge(n, &text),
        Kind::Badged => {
            ids.shown.insert(id.to_string(), kids.clone());
            let content = nth(sc, id, 0, ids);
            let b = match n.prop("badge") {
                Some(t) => Badged::new(content, NewWidget::new(Badge::with_text(t.to_string()))),
                None => Badged::new_optional(content, None),
            };
            NewWidget::new(b.with_badge_placement(placement(n.prop("placement")))).erased()
        }
        Kind::Collapse => {
            ids.shown.insert(id.to_string(), kids.clone());
            let c = CollapsePanel::new(n.prop("collapsed") == Some("1"), text, nth(sc, id, 0, ids));
            NewWidget::new(c).erased()
        }
        Kind::Prose => NewWidget::new(Prose::new(&text)).erased(),
        Kind::Radio => NewWidget::new(RadioButton::new(n.prop("checked") == Some("1"), text)).erased(),
        Kind::RadioGroup => {
            ids.shown.insert(id.to_string(), kids.clone());
            NewWidget::new(RadioGroup::new(nth(sc, id, 0, ids))).erased()
        }
        Kind::Stepper => {
            let (v, st, lo, hi) = stepnums(n);
            NewWidget::new(StepInput::<f64>::new(v, st, lo, hi).with_wrap(n.prop("wrap") == Some("1"))).erased()
        }
        Kind::Svg => NewWidget::new(Svg::new(svgtree(sc, id))).erased(),
        Kind::TextArea => {
            // as a text box, more lines: Enter makes a new one
            let area = NewWidget::new(
                TextArea::new_editable(&text).with_insert_newline(InsertNewline::OnEnter).with_read_only(n.prop("readonly") == Some("1")),
            );
            ids.node.insert(area.id(), id.to_string());
            let mut t = TextInput::from_text_area(area);
            if let Some(p) = n.prop("placeholder") {
                t = t.with_placeholder(p.to_string());
            }
            NewWidget::new(t).erased()
        }
        Kind::VarLabel => NewWidget::new(VariableLabel::new(text).with_initial_weight(weight(n))).erased(),
        Kind::Pages => {
            let count = n.num("count").map_or(1, |c| c.max(1.0) as usize);
            let page = n.num("page").map_or(0, |p| p.max(0.0) as usize).min(count - 1);
            NewWidget::new(Pagination::new(count).active_page(page)).erased()
        }
        // a window's contents, as a box's (its window is App's: a Gui)
        Kind::Window => {
            ids.shown.insert(id.to_string(), kids.clone());
            let b = match kids.first() {
                Some(c) => SizedBox::new(build(sc, c, ids)),
                None => SizedBox::empty(),
            };
            NewWidget::new(b).erased()
        }
        Kind::Box => {
            ids.shown.insert(id.to_string(), kids.clone());
            let mut b = match kids.first() {
                Some(c) => SizedBox::new(build(sc, c, ids)),
                None => SizedBox::empty(),
            };
            if let Some(w) = len(n.num("width")) {
                b = b.width(w);
            }
            if let Some(h) = len(n.num("height")) {
                b = b.height(h);
            }
            NewWidget::new(b).erased()
        }
        // never laid out (laid): shown as a layer when opened (menu.rs)
        Kind::Menu | Kind::Item => NewWidget::new(SizedBox::empty()).erased(),
        // its picture: App::canvases
        Kind::Canvas => NewWidget::new(canvas::CanvasView::new(n)).erased(),
    };
    let mut w = w.with_props(styles(n, pickof(sc, id, ids)));
    w.options.disabled = n.prop("disabled") == Some("1");
    ids.node.insert(w.id(), id.to_string());
    ids.widget.insert(id.to_string(), w.id());
    w
}

/// the children a node lays out: without its window nodes (they are windows
/// of their own, wherever they are in the tree) and menus (shown when opened)
fn laid(sc: &Scene, id: &str) -> Vec<String> {
    let n = &sc.nodes[id];
    if n.kind == Kind::Canvas {
        return Vec::new(); // what it draws with, laid out nowhere
    }
    n.children.iter().filter(|c| sc.nodes.get(*c).is_none_or(|k| !k.kind.aside())).cloned().collect()
}

/// the window nodes under id, in the tree's order (one in another after it)
fn window_nodes(sc: &Scene, id: &str, out: &mut Vec<String>) {
    let Some(n) = sc.nodes.get(id) else { return };
    for c in &n.children {
        if sc.nodes.get(c).is_some_and(|k| k.kind == Kind::Window) {
            out.push(c.clone());
        }
        window_nodes(sc, c, out);
    }
}

/// the window a node shows in: the window node it is in, or the root's
fn owner(sc: &Scene, id: &str) -> String {
    let mut p = Some(id.to_string());
    while let Some(i) = p {
        match sc.nodes.get(&i) {
            Some(n) if n.kind == Kind::Window => return i,
            Some(n) => p = n.parent.clone(),
            None => break,
        }
    }
    ROOT.to_string()
}

/// a child's share of its row or column (0: as big as it is)
fn flex(sc: &Scene, id: &str) -> f64 {
    sc.nodes[id].num("flex").filter(|f| *f > 0.0).unwrap_or(0.0)
}

/// which of new keep their widgets: in the order of old, the most of them
/// (a longest common subsequence), none of those made anew (created); for each
/// of old and of new whether it is one of them
fn keep(old: &[String], new: &[String], created: &BTreeSet<String>) -> (Vec<bool>, Vec<bool>) {
    let (n, m) = (old.len(), new.len());
    let mut t = vec![vec![0u32; m + 1]; n + 1];
    for i in (0..n).rev() {
        for j in (0..m).rev() {
            t[i][j] = if old[i] == new[j] && !created.contains(&new[j]) {
                t[i + 1][j + 1] + 1
            } else {
                t[i + 1][j].max(t[i][j + 1])
            };
        }
    }
    let (mut ko, mut kn) = (vec![false; n], vec![false; m]);
    let (mut i, mut j) = (0, 0);
    while i < n && j < m {
        if old[i] == new[j] && !created.contains(&new[j]) {
            ko[i] = true;
            kn[j] = true;
            i += 1;
            j += 1;
        } else if t[i + 1][j] >= t[i][j + 1] {
            i += 1;
        } else {
            j += 1;
        }
    }
    (ko, kn)
}

/*
 * The widgets made to match the scene after its shape changed: from the root
 * down, each row's, column's, scroll's and box's children compared with those
 * its widget has; those that stay keep their widgets, and so their state (the
 * focus, the text being edited, a scroll's place), the others go, the new
 * ones are made (a node moved is made again in its new place).
 */
fn sync(root: &mut RenderRoot, sc: &Scene, ids: &mut Ids, created: &BTreeSet<String>, start: &str) {
    let mut todo = vec![start.to_string()];
    while let Some(p) = todo.pop() {
        let (Some(n), Some(&wid)) = (sc.nodes.get(&p), ids.widget.get(&p)) else { continue };
        let old = ids.shown.get(&p).cloned().unwrap_or_default();
        let new = laid(sc, &p);
        if n.kind == Kind::List {
            // its children with widgets: those whose place has another node made again
            let act = ids.active.get(&p).cloned().unwrap_or_default();
            root.edit_widget(wid, |mut w| {
                let mut v = w.downcast::<VirtualScroll>();
                for (idx, (node, cw)) in act {
                    let now = new.get(idx);
                    if now == Some(&node) && !created.contains(&node) {
                        todo.push(node);
                        continue;
                    }
                    VirtualScroll::remove_child(&mut v, idx);
                    ids.forget(sc, &node, cw);
                    let a = ids.active.entry(p.clone()).or_default();
                    a.remove(&idx);
                    if let Some(c) = now {
                        let child = build(sc, c, ids);
                        let cid = child.id();
                        VirtualScroll::add_child(&mut v, idx, child);
                        ids.active.entry(p.clone()).or_default().insert(idx, (c.clone(), cid));
                    }
                }
                VirtualScroll::set_len(&mut v, new.len());
            });
            ids.shown.insert(p, new);
            continue;
        }
        let (ko, kn) = keep(&old, &new, created);
        let kind = n.kind;
        root.edit_widget(wid, |mut w| match kind {
            Kind::Column | Kind::Row => {
                let mut f = w.downcast::<Flex>();
                for i in (0..old.len()).rev() {
                    if !ko[i] {
                        Flex::remove(&mut f, i);
                    }
                }
                for (j, c) in new.iter().enumerate() {
                    if kn[j] {
                        Flex::set_params(&mut f, j, flex(sc, c));
                    } else {
                        let child = build(sc, c, ids);
                        Flex::insert(&mut f, j, child, flex(sc, c));
                    }
                }
            }
            Kind::Grid => {
                let mut gr = w.downcast::<Grid>();
                for i in (0..old.len()).rev() {
                    if !ko[i] {
                        Grid::remove(&mut gr, i);
                    }
                }
                let cols = gridcols(n);
                for (j, c) in new.iter().enumerate() {
                    if kn[j] {
                        Grid::set_params(&mut gr, j, gridpos(j, cols));
                    } else {
                        let child = build(sc, c, ids);
                        Grid::insert(&mut gr, j, child, gridpos(j, cols));
                    }
                }
                Grid::set_columns(&mut gr, vec![GridTrackSize::FRACTION; cols]);
                Grid::set_rows(&mut gr, vec![GridTrackSize::FRACTION; new.len().div_ceil(cols).max(1)]);
            }
            Kind::Scroll => {
                if !kn.first().copied().unwrap_or(old.is_empty()) {
                    let inner = match new.first() {
                        Some(c) => build(sc, c, ids),
                        None => NewWidget::new(Flex::column()).erased(),
                    };
                    Portal::set_child(&mut w.downcast::<Portal<dyn Widget>>(), inner);
                }
            }
            Kind::Box | Kind::Window => {
                if !kn.first().copied().unwrap_or(old.is_empty()) {
                    let mut b = w.downcast::<SizedBox>();
                    match new.first() {
                        Some(c) => SizedBox::set_child(&mut b, build(sc, c, ids)),
                        None => SizedBox::remove_child(&mut b),
                    }
                }
            }
            // one child, made again when it is another
            Kind::Align | Kind::Collapse | Kind::Badged => {
                if !kn.first().copied().unwrap_or(old.is_empty()) {
                    let child = nth(sc, &p, 0, ids);
                    match kind {
                        Kind::Align => Align::set_child(&mut w.downcast::<Align>(), child),
                        Kind::Collapse => CollapsePanel::set_child(&mut w.downcast::<CollapsePanel>(), child),
                        _ => Badged::set_content(&mut w.downcast::<Badged>(), child),
                    }
                }
            }
            // two: each in its place
            Kind::Split => {
                let mut sp = w.downcast::<Split<dyn Widget, dyn Widget>>();
                for i in 0..2 {
                    let same = old.get(i) == new.get(i) && new.get(i).is_none_or(|c| !created.contains(c));
                    if !same {
                        let child = nth(sc, &p, i, ids);
                        if i == 0 {
                            Split::set_child1(&mut sp, child);
                        } else {
                            Split::set_child2(&mut sp, child);
                        }
                    }
                }
            }
            _ => {}
        });
        ids.shown.insert(p, new.clone());
        for (j, c) in new.iter().enumerate() {
            if kn[j] {
                todo.push(c.clone());
            }
        }
    }
    // the nodes gone: their widgets with them (the root's sync: all windows')
    if start != ROOT {
        return;
    }
    ids.widget.retain(|id, _| sc.nodes.contains_key(id));
    ids.shown.retain(|id, _| sc.nodes.contains_key(id));
    ids.node.retain(|_, id| sc.nodes.contains_key(id));
}

/// a window's contents (the root's: the scene but its windows), with some
/// room around it
fn content(sc: &Scene, ids: &mut Ids, node: &str) -> NewWidget<dyn Widget> {
    let root = build(sc, node, ids);
    let w = NewWidget::new(SizedBox::new(root)).with_props(margin(&sc.nodes[node])).erased();
    ids.room.insert(node.to_string(), w.id());
    w
}

/// the room around a window's contents: its margin (the root's, a window
/// node's), else 8 pixels
fn margin(n: &scene::Node) -> Padding {
    Padding::all(len(n.num("margin")).unwrap_or(Length::px(8.0)))
}

/// how far an animation is, eased (slow at both ends)
fn ease(a: &Anim) -> f64 {
    let t = (a.start.elapsed().as_secs_f64() / a.secs).clamp(0.0, 1.0);
    t * t * (3.0 - 2.0 * t)
}

/// a part of the window (x y w h) to draw alone, made bigger so that its
/// size repeats from frame to frame: what draws a part of a size (vello_cpu's
/// render context, the GPU's texture) is made anew for each new size (vello_cpu:
/// ~750 allocations). The size have (the last part's) if it covers the part
/// and is not much bigger, else the part's rounded up to 64 pixels; moved
/// back into the window (fw x fh) where it would reach past it
fn grow(part: (u32, u32, u32, u32), have: Option<(u32, u32)>, fw: u32, fh: u32) -> (u32, u32, u32, u32) {
    let (x, y, w, h) = part;
    let up = |v: u32, max: u32| v.div_ceil(64).saturating_mul(64).min(max);
    let (w2, h2) = match have {
        Some((cw, ch)) if cw >= w && ch >= h && cw <= fw && ch <= fh && (cw as u64 * ch as u64) <= 4 * (up(w, fw) as u64 * up(h, fh) as u64) => (cw, ch),
        _ => (up(w, fw), up(h, fh)),
    };
    (x.min(fw - w2), y.min(fh - h2), w2, h2)
}

/// the device all windows on the GPU share (gpu::Shared)
#[cfg(feature = "gpu")]
type Device = std::rc::Rc<gpu::Shared>;
#[cfg(not(feature = "gpu"))]
type Device = ();

/// what draws the window
enum Painter {
    #[cfg(feature = "gpu")]
    Gpu(gpu::Gpu),
    Cpu {
        surface: softbuffer::Surface<Arc<Window>, Arc<Window>>,
        renderer: masonry_imaging::vello_cpu::Renderer, // the whole window's
        partr: masonry_imaging::vello_cpu::Renderer,    // a part's
        rgba: Vec<u8>,
        size: Option<(u32, u32)>, // partr's (the last part's): grow
    },
}

impl Painter {
    /// the GPU's, unless -p or there is none (on the device of the other
    /// windows, dev, if it is there); else the processor's
    #[allow(unused_variables)]
    fn new(window: &Arc<Window>, cpu: bool, dev: Option<Device>) -> (Painter, String) {
        #[cfg(feature = "gpu")]
        if !cpu && (dev.is_some() || gpu::present()) {
            match gpu::Gpu::new(window.clone(), dev) {
                Ok(g) => {
                    let name = format!("gpu {}", g.name);
                    return (Painter::Gpu(g), name);
                }
                Err(e) => eprintln!("ui: no GPU ({e}): on the processor"),
            }
        }
        let ctx = softbuffer::Context::new(window.clone()).expect("softbuffer");
        let surface = softbuffer::Surface::new(&ctx, window.clone()).expect("softbuffer surface");
        let renderer = masonry_imaging::vello_cpu::new_headless_renderer().expect("vello_cpu");
        let partr = masonry_imaging::vello_cpu::new_headless_renderer().expect("vello_cpu");
        (Painter::Cpu { surface, renderer, partr, rgba: Vec::new(), size: None }, "cpu".into())
    }

    /// the GPU's device is lost (its driver gone): this painter draws no more
    fn lost(&self) -> bool {
        match self {
            #[cfg(feature = "gpu")]
            Painter::Gpu(g) => g.lost(),
            Painter::Cpu { .. } => false,
        }
    }

    /// its device, for the next window to share
    fn device(&self) -> Option<Device> {
        match self {
            #[cfg(feature = "gpu")]
            Painter::Gpu(g) => Some(g.shared()),
            Painter::Cpu { .. } => None,
        }
    }

    fn gpu(&self) -> bool {
        match self {
            #[cfg(feature = "gpu")]
            Painter::Gpu(_) => true,
            Painter::Cpu { .. } => false,
        }
    }

    /// frame (fw x fh) into the window: all of it, or only part (x y w h:
    /// what changed), the rest as it was; false: it is not there (the window
    /// shows what it did)
    #[must_use]
    fn paint(&mut self, frame: PreparedFrame<'_>, fw: u32, fh: u32, part: Option<(u32, u32, u32, u32)>) -> bool {
        match self {
            #[cfg(feature = "gpu")]
            Painter::Gpu(g) => {
                if let Err(e) = g.render(frame, fw, fh, part) {
                    eprintln!("ui: render: {e}");
                    return false;
                }
                true
            }
            Painter::Cpu { surface, renderer, partr, rgba, size } => {
                let (Some(w), Some(h)) = (NonZeroU32::new(fw), NonZeroU32::new(fh)) else {
                    return false;
                };
                if surface.resize(w, h).is_err() {
                    return false;
                }
                let Ok(mut buf) = surface.buffer_mut() else { return false };
                // the buffer keeps the last frame (age 1): else all of it
                let (x, y, pw, ph) = match part {
                    Some(p) if buf.age() == 1 => {
                        let p = grow(p, *size, fw, fh);
                        *size = Some((p.2, p.3));
                        p
                    }
                    _ => (0, 0, fw, fh),
                };
                let n = pw as usize * ph as usize;
                rgba.resize(n * 4, 0);
                let target = ImageBufferTarget {
                    data: rgba,
                    width: pw,
                    height: ph,
                    bytes_per_row: pw as usize * 4,
                    format: ImageBufferFormat::Rgba8Unorm,
                };
                // the whole window and its parts each by a renderer of its own:
                // a renderer is made anew for each new size (grow)
                let (mut frame, r) = if (pw, ph) == (fw, fh) { (frame, renderer) } else { (frame.region(x, y, pw, ph), partr) };
                if let Err(e) = r.render_source_into(&mut frame, target) {
                    eprintln!("ui: render: {e}");
                    return false;
                }
                for (row, src) in rgba.chunks_exact(pw as usize * 4).enumerate() {
                    let o = (y as usize + row) * fw as usize + x as usize;
                    for (p, c) in buf[o..o + pw as usize].iter_mut().zip(src.chunks_exact(4)) {
                        *p = (c[0] as u32) << 16 | (c[1] as u32) << 8 | c[2] as u32;
                    }
                }
                let damage = softbuffer::Rect {
                    x,
                    y,
                    width: NonZeroU32::new(pw).unwrap(),
                    height: NonZeroU32::new(ph).unwrap(),
                };
                buf.present_with_damage(&[damage]).is_ok()
            }
        }
    }
}

/// frames in a row that fail and are drawn again at once (redraw)
const MISSED: u32 = 5;

/// a window: the root's (the process's) or a window node's
struct Gui {
    node: String, // ROOT, or the window node's id
    kind: (String, bool, Option<(f64, f64)>), // a window node's role, modal and x y as its window has them
    window: Arc<Window>,
    painter: Painter,
    root: RenderRoot,
    reducer: WindowEventReducer,
    background: masonry::peniko::Color, // the frame's, the theme's window colour (look.rs)
    drawn: Option<(u32, u32, [f32; 4])>, // the size and background of the picture shown: the same, only what changed is drawn again
    missed: u32,                         // frames in a row that did not get into the window
    hidden: bool,                        // hidden by the window system (winit's Occluded): not drawn meanwhile
    asked: Option<(f64, f64)>,           // the size its node (root or window) asked for last, logical: asked again only when it changes
    pointer: (f64, f64),                 // where the pointer is in the window
    b3at: Option<(f64, f64)>,            // button 3 pressed there: a click plumbs (as acme)
    wheel: (f64, f64),                   // the wheel's pixels not given to the widgets yet
    layers: Vec<(WidgetId, &'static str)>, // Masonry's layers open (a select's list, a tooltip, a menu): their roots, kinds
    menus: Vec<Open>,                      // the menus open, the one opened first, then its submenus
    tip: Option<(WidgetId, (f64, f64))>,   // the tooltip shown (its layer), where the pointer was then
    grab: Option<(String, u8, (f64, f64))>, // buttons pressed on a canvas with input 1: the node, which (bits), its place (window pixels)
    over: Option<String>,                   // the canvas with input 1 the pointer is on
    held: Option<(String, u8, (f64, f64))>, // a button pressed on a node with mouse 2: the node, the button, the node's place (window pixels)
    picklist: Option<String>,               // the selectable list pressed in last: the arrow keys move its pick
    focused: Option<String>,                // the node with the keyboard's focus, as last told (focus, blur)
    wcursor: masonry::core::CursorIcon,     // the pointer's shape Masonry's widgets ask for
    cursor: masonry::core::CursorIcon,      // the one shown (a node's cursor over it)
    later: Option<mpsc::Receiver<Vec<Blob<u8>>>>, // its other fonts, being read (laterfonts)
    gpuretry: Option<std::time::Instant>, // on the processor since the GPU was lost: the GPU tried again then
    gpuloss: Option<(std::time::Instant, u32)>, // the GPU's last loss, and how many came close together (the retry's backoff)
}

/// a layer (lid) opened at at (logical) moved into its window g as far as it
/// must: left so that its right edge is the window's, or its right edge at
/// left if given (a submenu beside its menu), and up
fn fit(g: &mut Gui, lid: WidgetId, at: masonry::kurbo::Point, left: Option<f64>) {
    let sf = g.root.scale_factor();
    let size = g.window.inner_size();
    let (ww, wh) = (size.width as f64 / sf, size.height as f64 / sf);
    let Some(b) = g.root.get_widget(lid).map(|w| w.ctx().bounding_box()) else { return };
    let mut p = at;
    if b.x1 > ww {
        p.x = (left.unwrap_or(ww) - b.width()).max(0.0);
    }
    if b.y1 > wh {
        p.y = (wh - b.height()).max(0.0);
    }
    if p != at {
        g.root.reposition_layer(lid, p);
    }
}

/// how long the pointer rests on a node with a tooltip before it shows
const TIPWAIT: std::time::Duration = std::time::Duration::from_millis(600);

/// the pointer's shape in window g: the cursor of the node under it (the
/// deepest with one; while a button pressed on a node with mouse 2 is held,
/// that node's), else the widget's (Masonry's)
fn recursor(fs: &Fs, g: &mut Gui) {
    let named = |id: &str| fs.scene.nodes.get(id).and_then(|n| n.prop("cursor")).and_then(|c| c.parse::<masonry::core::CursorIcon>().ok());
    let c = match &g.held {
        Some((id, ..)) => named(id),
        None => under(fs, &g.node, g.pointer, |n| n.prop("cursor").is_some_and(|c| c.parse::<masonry::core::CursorIcon>().is_ok()))
            .and_then(|(id, _, _)| named(&id)),
    }
    .unwrap_or(g.wcursor);
    if c != g.cursor {
        g.window.set_cursor(c);
        g.cursor = c;
    }
}

/// the tooltip of window g gone (and the one waiting)
fn untip(g: &mut Gui) {
    if let Some((lid, _)) = g.tip.take() {
        g.layers.retain(|l| l.0 != lid);
        g.root.remove_layer(lid);
        g.window.request_redraw();
    }
}

/// a menu open in a window (menu.rs)
struct Open {
    layer: WidgetId, // its layer's root, a menu::Menu
    node: String,    // the menu node
    sig: String,     // what it showed (menusig): changed, it closes
}

/// a property moving to its new value (animate), from as shown when it changed
struct Anim {
    from: f64,
    to: f64,
    start: std::time::Instant,
    secs: f64,
}

/// the properties a kind animates (a node's animate: milliseconds)
fn animated(kind: Kind) -> &'static [&'static str] {
    match kind {
        Kind::Progress | Kind::Slider => &["value"],
        Kind::Box => &["width", "height"],
        _ => &[],
    }
}

/// a property of a widget there, as the animation has it now
fn setnum(w: WidgetMut<'_, dyn Widget>, kind: Kind, key: &str, v: f64) {
    let mut w = w;
    match (kind, key) {
        (Kind::Progress, _) => ProgressBar::set_progress(&mut w.downcast::<ProgressBar>(), Some(v.clamp(0.0, 1.0))),
        (Kind::Slider, _) => Slider::set_value(&mut w.downcast::<Slider>(), v),
        (Kind::Box, "width") => SizedBox::set_width(&mut w.downcast::<SizedBox>(), Length::px(v.max(0.0))),
        (Kind::Box, _) => SizedBox::set_height(&mut w.downcast::<SizedBox>(), Length::px(v.max(0.0))),
        _ => {}
    }
}

/// the time between frames while something moves (animations, Masonry's, a
/// scroll): the display's 60 Hz. Through draw(3) nothing paces a client (Vulkan's
/// swapchain does, wsys' s events): without it, frames as fast as they draw.
const FRAME: std::time::Duration = std::time::Duration::from_micros(16_667);
/// a step of the wheel, in pixels (Masonry's line), given out over frames: a
/// part of what is left each frame, so a scroll starts at once and slows down
const WHEELLINE: f64 = 120.0;
const WHEELPART: f64 = 0.35;

/// the window's size as its node asks (width height, logical pixels: the
/// root's for ui's window, a window node's), when that changed; one of them
/// alone keeps the other as the window is. The window system's answer comes
/// as a resize; the user may resize the window afterwards.
fn asksize(g: &mut Gui, n: &scene::Node) {
    let (w, h) = (n.num("width"), n.num("height"));
    if w.is_none() && h.is_none() {
        return;
    }
    let cur = g.window.inner_size().to_logical::<f64>(g.window.scale_factor());
    let want = (w.unwrap_or(cur.width).max(1.0), h.unwrap_or(cur.height).max(1.0));
    if g.asked == Some(want) {
        return;
    }
    g.asked = Some(want);
    let _ = g.window.request_inner_size(winit::dpi::LogicalSize::new(want.0, want.1));
}

/// the widget at wid or under it (depth first) that takes the keyboard's focus
fn focusable(root: &RenderRoot, wid: WidgetId) -> Option<WidgetId> {
    fn down(w: masonry::core::WidgetRef<'_, dyn masonry::core::Widget>) -> Option<WidgetId> {
        if w.ctx().accepts_focus() {
            return Some(w.id());
        }
        w.children().into_iter().find_map(down)
    }
    down(root.get_widget(wid)?)
}

/// what a node's widget holds that the scene does not, kept when the
/// widget is made anew (a node moved, a stack's children changed): a text's
/// selection or cursor, a scroll's place, a split's bar, a fold, a list's
/// first item shown
enum Held {
    Sel(std::ops::Range<usize>),
    Place(masonry::kurbo::Point),
    Bar(SplitPoint),
    Folded(bool),
    Anchor(usize),
}

/// the text area at or under widget wid (a text box's, a prose's)
fn area(root: &RenderRoot, wid: WidgetId) -> Option<(WidgetId, bool)> {
    fn down(w: masonry::core::WidgetRef<'_, dyn Widget>) -> Option<(WidgetId, bool)> {
        if w.downcast::<TextArea<true>>().is_some() {
            return Some((w.id(), true));
        }
        if w.downcast::<TextArea<false>>().is_some() {
            return Some((w.id(), false));
        }
        w.children().into_iter().find_map(down)
    }
    down(root.get_widget(wid)?)
}

fn held(root: &RenderRoot, kind: Kind, wid: WidgetId) -> Option<Held> {
    if !matches!(kind, Kind::TextBox | Kind::TextArea | Kind::Prose | Kind::Scroll | Kind::Split | Kind::Collapse | Kind::List) {
        return None;
    }
    let w = root.get_widget(wid)?;
    match kind {
        Kind::TextBox | Kind::TextArea | Kind::Prose => {
            let (a, ed) = area(root, wid)?;
            let a = root.get_widget(a)?;
            let r = if ed {
                a.downcast::<TextArea<true>>()?.inner().selection_byte_range()
            } else {
                a.downcast::<TextArea<false>>()?.inner().selection_byte_range()
            };
            Some(Held::Sel(r))
        }
        Kind::Scroll => Some(Held::Place(w.downcast::<Portal<dyn Widget>>()?.inner().get_viewport_pos())),
        Kind::Split => Some(Held::Bar(w.downcast::<Split<dyn Widget, dyn Widget>>()?.inner().get_split_point())),
        Kind::Collapse => w
            .children()
            .into_iter()
            .find_map(|c| c.downcast::<masonry::widgets::DisclosureButton>().map(|d| Held::Folded(!d.inner().is_disclosed()))),
        Kind::List => Some(Held::Anchor(w.downcast::<VirtualScroll>()?.inner().anchor_index())),
        _ => None,
    }
}

/// what held kept, into node's new widget wid
fn give(root: &mut RenderRoot, wid: WidgetId, h: Held) {
    if root.get_widget(wid).is_none() {
        return;
    }
    match h {
        Held::Sel(r) => {
            let Some((a, ed)) = area(root, wid) else { return };
            root.edit_widget(a, |mut w| {
                if ed {
                    TextArea::<true>::select_byte_range(&mut w.downcast(), r.start, r.end);
                } else {
                    TextArea::<false>::select_byte_range(&mut w.downcast(), r.start, r.end);
                }
            });
        }
        Held::Place(p) => root.edit_widget(wid, |mut w| {
            Portal::set_viewport_pos_after_layout(&mut w.downcast::<Portal<dyn Widget>>(), p)
        }),
        Held::Bar(b) => root.edit_widget(wid, |mut w| {
            Split::set_split_point(&mut w.downcast::<Split<dyn Widget, dyn Widget>>(), b)
        }),
        Held::Folded(f) => root.edit_widget(wid, |mut w| CollapsePanel::set_collapsed(&mut w.downcast::<CollapsePanel>(), f)),
        Held::Anchor(i) => root.edit_widget(wid, |mut w| VirtualScroll::scroll_to(&mut w.downcast::<VirtualScroll>(), i)),
    }
}

/// a window node's own rect: where its window's contents are on the screen
/// (as ctl's for the root's), its nodes' rects inside it
fn winrect(fs: &mut Fs, g: &Gui) {
    if g.node == ROOT {
        return;
    }
    if let Ok(p) = g.window.inner_position() {
        let s = g.window.inner_size();
        fs.rects.insert(g.node.clone(), [p.x, p.y, p.x + s.width as i32, p.y + s.height as i32]);
    }
}

/// a named key's name in chord's names
fn keyname(n: &NamedKey) -> Option<&'static str> {
    Some(match n {
        NamedKey::Escape => "esc",
        NamedKey::Enter => "enter",
        NamedKey::Tab => "tab",
        NamedKey::Backspace => "bs",
        NamedKey::Delete => "del",
        NamedKey::Insert => "ins",
        NamedKey::Home => "home",
        NamedKey::End => "end",
        NamedKey::PageUp => "pgup",
        NamedKey::PageDown => "pgdown",
        NamedKey::ArrowUp => "up",
        NamedKey::ArrowDown => "down",
        NamedKey::ArrowLeft => "left",
        NamedKey::ArrowRight => "right",
        NamedKey::F1 => "F1",
        NamedKey::F2 => "F2",
        NamedKey::F3 => "F3",
        NamedKey::F4 => "F4",
        NamedKey::F5 => "F5",
        NamedKey::F6 => "F6",
        NamedKey::F7 => "F7",
        NamedKey::F8 => "F8",
        NamedKey::F9 => "F9",
        NamedKey::F10 => "F10",
        NamedKey::F11 => "F11",
        NamedKey::F12 => "F12",
        _ => return None,
    })
}

/// a key's name in a node's keys (ui(4)): ^s (control and s), alt-x, a
/// named key (F1..F12 esc enter tab bs del ins home end pgup pgdown up down
/// left right) with shift- too; none for the others
fn chord(k: &masonry::core::keyboard::KeyboardEvent) -> Option<String> {
    let m = &k.modifiers;
    let (name, named) = match &k.key {
        Key::Character(c) => (c.to_lowercase(), false),
        Key::Named(n) => (keyname(n)?.to_string(), true),
    };
    let mut c = String::new();
    if m.alt() {
        c += "alt-";
    }
    if m.shift() && named {
        c += "shift-";
    }
    if m.ctrl() {
        c += "^";
    }
    Some(c + &name)
}

/// the node whose keys take chord: the one with the focus or the nearest
/// above it, up to its window's node (gw); without a focus gw's own
fn keyed(sc: &Scene, from: Option<&str>, gw: &str, chord: &str) -> Option<String> {
    let mut p = Some(from.unwrap_or(gw).to_string());
    while let Some(id) = p {
        let n = sc.nodes.get(&id)?;
        if n.prop("keys").is_some_and(|ks| ks.split_whitespace().any(|k| k == chord)) {
            return Some(id);
        }
        if id == gw {
            break;
        }
        p = n.parent.clone();
    }
    None
}

/// two presses of a button this close together: a double click
const DOUBLE: std::time::Duration = std::time::Duration::from_millis(400);

/// the node of window gw that asks for the mouse (mouse 1 or 2) at at (the
/// window's pixels), the deepest of them, and where in it
fn pointed(fs: &Fs, gw: &str, at: (f64, f64)) -> Option<(String, i32, i32)> {
    under(fs, gw, at, |n| matches!(n.prop("mouse"), Some("1" | "2")))
}

/// the menu of the node of window gw under at (the window's pixels) with a
/// menu (the deepest), and that node
fn menuat(fs: &Fs, gw: &str, at: (f64, f64)) -> Option<(String, String)> {
    let sc = &fs.scene;
    let ismenu = |n: &scene::Node| n.prop("menu").and_then(|m| sc.nodes.get(m)).is_some_and(|m| m.kind == Kind::Menu);
    let (id, _, _) = under(fs, gw, at, ismenu)?;
    Some((sc.nodes[&id].prop("menu")?.to_string(), id))
}

/// a menu node's rows (menu.rs)
fn menurows(sc: &Scene, m: &str) -> Vec<menu::Row> {
    let Some(n) = sc.nodes.get(m) else { return Vec::new() };
    n.children
        .iter()
        .filter_map(|c| {
            let k = sc.nodes.get(c)?;
            let (text, disabled) = (k.prop("text").unwrap_or("").to_string(), k.prop("disabled") == Some("1"));
            Some(match k.kind {
                Kind::Item => menu::Row::Item {
                    node: c.clone(),
                    text,
                    hint: k.prop("hint").unwrap_or("").to_string(),
                    checked: k.prop("checked").map(|v| v == "1"),
                    disabled,
                },
                Kind::Menu => menu::Row::Sub { node: c.clone(), text, disabled },
                _ => menu::Row::Line,
            })
        })
        .collect()
}

/// what a menu shows: its properties, its rows' kinds and properties (an open
/// menu whose changes closes)
fn menusig(sc: &Scene, m: &str) -> Option<String> {
    let n = sc.nodes.get(m).filter(|n| n.kind == Kind::Menu)?;
    let mut s = format!("{:?}", n.props);
    for c in &n.children {
        if let Some(k) = sc.nodes.get(c) {
            s += &format!("\n{c} {} {:?}", k.kind.name(), k.props);
        }
    }
    Some(s)
}

/// the deepest node of window gw at at (the window's pixels) that want
/// takes, and where in it
fn under(fs: &Fs, gw: &str, at: (f64, f64), want: impl Fn(&scene::Node) -> bool) -> Option<(String, i32, i32)> {
    let sc = &fs.scene;
    let (px, py) = (at.0.floor() as i32, at.1.floor() as i32);
    sc.nodes
        .iter()
        .filter(|(id, n)| n.kind != Kind::Window && want(n) && owner(sc, id) == gw)
        .filter_map(|(id, _)| {
            let r = fs.rects.get(id)?;
            (px >= r[0] && px < r[2] && py >= r[1] && py < r[3]).then(|| (id.clone(), px - r[0], py - r[1]))
        })
        .max_by_key(|(id, _, _)| depth(sc, id))
}

/// how deep node id is in the scene (the root 0)
fn depth(sc: &Scene, id: &str) -> usize {
    let mut d = 0;
    let mut p = sc.nodes.get(id).and_then(|n| n.parent.clone());
    while let Some(q) = p {
        d += 1;
        p = sc.nodes.get(&q).and_then(|n| n.parent.clone());
    }
    d
}

/// the node with the keyboard's focus in window g: the focused widget's
/// (a text box's is its area's), else the deepest whose widget has it inside
/// (a widget of Masonry's own in it: a select's)
fn focusnode(sc: &Scene, ids: &Ids, g: &Gui) -> Option<String> {
    let f = g.root.focused_widget()?;
    if let Some(n) = ids.node.get(&f).filter(|n| sc.nodes.contains_key(*n)) {
        return Some(n.clone());
    }
    ids.widget
        .iter()
        .filter(|(id, w)| owner(sc, id) == g.node && g.root.get_widget(**w).is_some_and(|w| w.ctx().has_focus_target()))
        .max_by_key(|(id, _)| depth(sc, id))
        .map(|(id, _)| id.clone())
}

/// whether node id is node r or under it
fn within(sc: &Scene, id: &str, r: &str) -> bool {
    let mut p = Some(id.to_string());
    while let Some(q) = p {
        if q == r {
            return true;
        }
        p = sc.nodes.get(&q).and_then(|n| n.parent.clone());
    }
    false
}

/// a canvas node shown: the widget that has its picture, its size as told
/// last, and whether a picture given to the widget is still to be drawn
struct CanvasState {
    widget: WidgetId,
    size: (f64, f64, f64), // logical width and height, the scale
    pending: bool,
}

/// whether node id is a canvas whose client takes its raw input
fn rawinput(sc: &Scene, id: &str) -> bool {
    sc.nodes.get(id).is_some_and(|n| n.kind == Kind::Canvas && n.prop("input") == Some("1") && n.prop("disabled") != Some("1"))
}

/// the modifiers in a canvas' events: letters of s c a m, or -
fn modnames(m: winit::keyboard::ModifiersState) -> String {
    let s: String = [(m.shift_key(), 's'), (m.control_key(), 'c'), (m.alt_key(), 'a'), (m.super_key(), 'm')]
        .iter()
        .filter(|(on, _)| *on)
        .map(|(_, c)| *c)
        .collect();
    if s.is_empty() { "-".into() } else { s }
}

/// a key in a canvas' event: key mods name, or text mods 'characters'
fn rawkey(k: &masonry::core::keyboard::KeyboardEvent, m: winit::keyboard::ModifiersState) -> Option<String> {
    let m = modnames(m);
    match &k.key {
        Key::Character(c) => Some(format!("text {m} '{}'", c.replace('\\', "\\\\").replace('\n', "\\n").replace('\'', "''"))),
        Key::Named(n) => keyname(n).map(|n| format!("key {m} {n}")),
    }
}

/// a window node's role, modal, and where it asked to be (x y), as made
fn winkind(n: &scene::Node) -> (String, bool, Option<(f64, f64)>) {
    let at = match (n.num("x"), n.num("y")) {
        (Some(x), Some(y)) => Some((x, y)),
        _ => None,
    };
    (n.prop("role").unwrap_or("window").to_string(), n.num("modal").unwrap_or(0.0) != 0.0, at)
}

struct App {
    canvas: HashMap<String, CanvasState>, // the canvas nodes shown
    mods: winit::keyboard::ModifiersState,
    anims: HashMap<(String, &'static str), Anim>,
    shownv: HashMap<(String, &'static str), f64>, // the animated properties as the widgets show them
    fs: Fs,
    out: Arc<Fd>, // to the clients
    guis: Vec<Gui>, // the root's window first, then the window nodes'
    ids: Ids,
    signals: mpsc::Receiver<(String, RenderRootSignal)>, // by the window's node
    signal_tx: mpsc::Sender<(String, RenderRootSignal)>,
    srv: String,
    cpu: bool,   // -p: on the processor
    debug: bool, // $UIDEBUG: the window's events and Masonry's signals on stderr
    lastframe: Option<std::time::Instant>, // the last frame of something moving (Masonry's AnimFrame: the time since)
    due: Option<std::time::Instant>,       // the next frame of something moving, not before then (FRAME)
    tipdue: Option<(String, String, std::time::Instant)>, // a tooltip to show then: the window node's, the node's
    reveals: Vec<(String, u8)>,            // nodes to scroll into view once a list made their widgets (reveal), tries left
    proxy: EventLoopProxy<UserEvent>,      // for the threads that read the fonts
    device: Option<Device>,                // the GPU's device the windows share (the first made it)
    lastpress: Option<(String, u8, std::time::Instant, (f64, f64))>, // the last press on a node with mouse 1: a second one soon is a double click
    lastdown: Option<(String, u8, std::time::Instant, (f64, f64), u8)>, // the last press on a canvas and its count (1 to 3)
    #[cfg(feature = "gpu")]
    early: Option<std::thread::JoinHandle<Result<gpu::Parts, String>>>, // that device, being made since main
    fonts: Option<(String, Vec<Blob<u8>>)>, // the theme's UI font and its family as read, for the next window
    laterfonts: Option<Vec<Blob<u8>>>,     // the other fonts, once read
}

impl App {
    /// the window of the node the root's or a window node's id is
    fn gui(&mut self, node: &str) -> Option<&mut Gui> {
        self.guis.iter_mut().find(|g| g.node == node)
    }

    /// the window node id shows in
    fn gui_of(&mut self, id: &str) -> Option<&mut Gui> {
        let o = owner(&self.fs.scene, id);
        self.gui(&o)
    }

    /// a window for window node (or the root): its winit window, Masonry's root
    fn make_gui(&mut self, el: &ActiveEventLoop, node: &str) -> Option<Gui> {
        let mut attrs = Window::default_attributes();
        if node == ROOT {
            attrs = attrs.with_title(self.fs.scene.title.clone());
        } else {
            let n = self.fs.scene.nodes.get(node)?;
            let w = n.num("width").unwrap_or(400.0);
            let h = n.num("height").unwrap_or(300.0);
            attrs = attrs.with_title(n.prop("title").unwrap_or(node).to_string()).with_inner_size(winit::dpi::LogicalSize::new(w, h));
            if let (Some(x), Some(y)) = (n.num("x"), n.num("y")) {
                attrs = attrs.with_position(winit::dpi::LogicalPosition::new(x, y));
            }
            // a dialog (modal: its window takes no clicks) or popup of the
            // window it is in (the root's, or a window node's), else a window
            // of its own
            let role = n.prop("role").unwrap_or("window");
            if role == "dialog" || role == "popup" {
                let host = n.parent.as_deref().map(|p| owner(&self.fs.scene, p)).unwrap_or_else(|| ROOT.to_string());
                let pw = self.guis.iter().find(|g| g.node == host).or_else(|| self.guis.iter().find(|g| g.node == ROOT));
                if let Some(rw) = pw.and_then(|g| g.window.window_handle().ok()).map(|h| h.as_raw()) {
                    attrs = unsafe { attrs.with_parent_window(Some(rw)) };
                }
            }
            if role == "popup" {
                attrs = attrs.with_decorations(false);
            }
            attrs = attrs.with_modal(n.num("modal").unwrap_or(0.0) != 0.0);
        }
        mark("window asked for");
        let window = match el.create_window(attrs) {
            Ok(w) => Arc::new(w),
            Err(e) => {
                eprintln!("ui: window {node}: {e}");
                if node != ROOT {
                    self.event(format!("close {node}"));
                }
                return None;
            }
        };
        mark("window made");
        let size = window.inner_size();
        let tx = self.signal_tx.clone();
        let tag = node.to_string();
        // the desktop's theme: colours (look.rs), the UI font
        let theme = desk::theme::current();
        let palette = look::Palette::from_theme(&theme);
        // the fonts as read for the windows before (the same UI font), else
        // read; the others as soon as they are read once
        let (now, later) = match &self.fonts {
            Some((f, now)) if *f == theme.uifont => (now.clone(), None),
            _ => {
                let (now, later) = fonts(&theme.uifont);
                self.fonts = Some((theme.uifont.clone(), now.clone()));
                self.laterfonts = None;
                (now, Some(later))
            }
        };
        let later = match (&self.laterfonts, later) {
            (Some(f), _) => {
                let (tx, rx) = mpsc::channel();
                let _ = tx.send(f.clone());
                Some(rx)
            }
            (None, Some(l)) => (!l.is_empty()).then(|| laterfonts(l, self.proxy.clone())),
            // still being read for the window before: read for this one too
            (None, None) => {
                let l = fontfiles(&theme.uifont).1;
                (!l.is_empty()).then(|| laterfonts(l, self.proxy.clone()))
            }
        };
        let mut fonts = now.into_iter();
        mark("fonts read");
        let first = fonts.next();
        if first.is_none() && node == ROOT {
            eprintln!("ui: no fonts in /lib/font/ttf: no text");
        }
        if node == ROOT {
            self.ids = Ids { pick: Some(palette.high), ..Ids::default() };
        }
        let mut root = RenderRoot::new(
            content(&self.fs.scene, &mut self.ids, node),
            move |s| {
                let _ = tx.send((tag.clone(), s));
            },
            RenderRootOptions {
                default_properties: Arc::new(look::property_set(&palette)),
                use_system_fonts: false,
                size_policy: WindowSizePolicy::User,
                size,
                scale_factor: window.scale_factor(),
                test_font: first,
            },
        );
        mark("widgets, the first font");
        for b in fonts {
            root.register_fonts(b);
        }
        mark("fonts and widgets");
        // the painter last: the GPU's device made meanwhile (early); none
        // there (no adapter): this window on the processor without a try
        #[allow(unused_mut)]
        let mut cpu = self.cpu;
        #[cfg(feature = "gpu")]
        if self.device.is_none() {
            if let Some(h) = self.early.take() {
                match h.join() {
                    Ok(Ok(p)) => self.device = Some(std::rc::Rc::new(gpu::Shared::from(p))),
                    Ok(Err(e)) => {
                        eprintln!("ui: no GPU ({e}): on the processor");
                        cpu = true;
                    }
                    Err(_) => {}
                }
            }
        }
        let (painter, renderer) = Painter::new(&window, cpu, self.device.clone());
        if let Some(d) = painter.device() {
            self.device = Some(d);
        }
        mark("painter made");
        if node == ROOT {
            self.fs.renderer = renderer;
            self.fs.size = (size.width, size.height);
        }
        let kind = self.fs.scene.nodes.get(node).filter(|_| node != ROOT).map_or_else(|| (String::new(), false, None), winkind);
        let mut g = Gui {
            node: node.to_string(),
            kind,
            window,
            painter,
            root,
            reducer: WindowEventReducer::default(),
            background: palette.background,
            drawn: None,
            missed: 0,
            hidden: false,
            asked: None,
            pointer: (0.0, 0.0),
            b3at: None,
            wheel: (0.0, 0.0),
            layers: Vec::new(),
            menus: Vec::new(),
            tip: None,
            grab: None,
            over: None,
            held: None,
            picklist: None,
            focused: None,
            wcursor: masonry::core::CursorIcon::Default,
            cursor: masonry::core::CursorIcon::Default,
            later,
            gpuretry: None,
            gpuloss: None,
        };
        // the size the node asks for (a window node's: made so already)
        if let Some(n) = self.fs.scene.nodes.get(node) {
            if node == ROOT {
                asksize(&mut g, n);
            } else {
                g.asked = Some((n.num("width").unwrap_or(400.0), n.num("height").unwrap_or(300.0)));
            }
        }
        Some(g)
    }

    /// the windows as the scene has them: one made for each window node new,
    /// gone with its node
    fn windows(&mut self, el: &ActiveEventLoop) {
        if self.guis.is_empty() {
            return; // (the root's first: resumed)
        }
        let sc = &self.fs.scene;
        let mut want = Vec::new();
        window_nodes(sc, ROOT, &mut want);
        self.guis.retain(|g| g.node == ROOT || want.contains(&g.node));
        for w in want {
            if self.guis.iter().any(|g| g.node == w) {
                continue;
            }
            if let Some(g) = self.make_gui(el, &w) {
                g.window.request_redraw();
                self.guis.push(g);
            }
        }
    }

    fn send(&self, msgs: Vec<Vec<u8>>) {
        for m in msgs {
            if self.out.write1(&m).is_err() {
                break;
            }
        }
    }

    fn event(&mut self, line: String) {
        let r = self.fs.event(line);
        self.send(r);
    }

    /// menu node m opened in window node gw's window at at (logical) at
    /// depth: 0 the first (the menus open there close; the client is told
    /// menu m by), 1 a submenu of it, ...; keys: its first row hot; held:
    /// opened by a press still held
    fn openmenu(&mut self, gw: &str, m: &str, by: Option<&str>, at: masonry::kurbo::Point, depth: usize, keys: bool, held: bool) {
        let Some(gi) = self.guis.iter().position(|g| g.node == gw) else { return };
        self.closemenus(gi, depth);
        let sc = &self.fs.scene;
        let (Some(n), Some(sig)) = (sc.nodes.get(m), menusig(sc, m)) else { return };
        let w = NewWidget::new(menu::Menu::new(depth, menurows(sc, m), &textstyles(n, false), held));
        let lid = w.id();
        let g = &mut self.guis[gi];
        g.root.add_layer(w, at);
        g.layers.push((lid, "menu"));
        // in the window: to the left (a submenu: of the menu it is in) and up as
        // far as it must
        let left = (depth > 0).then(|| g.menus.last().and_then(|o| g.root.get_widget(o.layer)).map(|w| w.ctx().bounding_box().x0)).flatten();
        fit(g, lid, at, left);
        g.menus.push(Open { layer: lid, node: m.to_string(), sig });
        if keys {
            g.root.edit_widget(lid, |mut w| menu::Menu::first(&mut w.downcast::<menu::Menu>()));
        }
        g.window.request_redraw();
        if let Some(b) = by {
            self.event(format!("menu {m} {b}"));
        }
    }

    /// the menus of window gi from depth on closed
    fn closemenus(&mut self, gi: usize, depth: usize) {
        let g = &mut self.guis[gi];
        while g.menus.len() > depth {
            let o = g.menus.pop().unwrap();
            g.layers.retain(|l| l.0 != o.layer);
            g.root.remove_layer(o.layer);
            g.window.request_redraw();
        }
    }

    /// child i of selectable list l picked (a press on it, a key): its
    /// selected, the event select l i child, the child's background (the
    /// theme's menuhigh), the child scrolled into view; picked already, nothing
    fn pick(&mut self, l: &str, i: usize) {
        let Some(c) = laid(&self.fs.scene, l).get(i).cloned() else { return };
        let Some(n) = self.fs.scene.nodes.get_mut(l) else { return };
        if n.num("selected") == Some(i as f64) {
            return;
        }
        n.props.insert("selected".to_string(), format!("{i}"));
        let o = owner(&self.fs.scene, l);
        if let Some(g) = self.guis.iter_mut().find(|g| g.node == o) {
            restylekids(g, &self.fs.scene, &self.ids, l);
            g.window.request_redraw();
        }
        if !self.reveal(&c) {
            self.reveals.retain(|r| r.0 != c);
            self.reveals.push((c.clone(), 4));
        }
        self.event(format!("select {l} {i} {c}"));
    }

    /// node id scrolled into view (reveal): the scrolls and lists it is in
    /// show it (Masonry's scroll pass: RenderRoot::scroll_to_widget); in a
    /// list that has made no widget for it yet, the list scrolls to it first
    /// (the outermost such): whether it was revealed, else it waits for the
    /// list's widgets (reveals)
    fn reveal(&mut self, id: &str) -> bool {
        let sc = &self.fs.scene;
        let o = owner(sc, id);
        let Some(gi) = self.guis.iter().position(|g| g.node == o) else { return true };
        if let Some(&wid) = self.ids.widget.get(id) {
            self.guis[gi].root.scroll_to_widget(wid);
            self.guis[gi].window.request_redraw();
            return true;
        }
        // the lists it is in, outermost first: the first whose child on the
        // way has no widget scrolls to it
        let mut path = Vec::new();
        let mut c = id.to_string();
        while let Some(p) = sc.nodes.get(&c).and_then(|n| n.parent.clone()) {
            match sc.nodes.get(&p).map(|n| n.kind) {
                Some(Kind::List) => {
                    if let Some(i) = laid(sc, &p).iter().position(|k| *k == c) {
                        path.push((p.clone(), i, c.clone()));
                    }
                }
                Some(Kind::Window) | None => break,
                _ => {}
            }
            c = p;
        }
        for (l, i, child) in path.into_iter().rev() {
            if self.ids.widget.contains_key(&child) {
                continue;
            }
            let Some(&lw) = self.ids.widget.get(&l) else { return true };
            let g = &mut self.guis[gi];
            g.root.edit_widget(lw, |mut w| VirtualScroll::scroll_to(&mut w.downcast::<VirtualScroll>(), i));
            g.window.request_redraw();
            return false;
        }
        // not in a list and no widget: nothing to show
        true
    }

    /// the tooltip of node id shown in window node gw's window under the
    /// pointer, if the pointer is still on it and no menu is open
    fn showtip(&mut self, gw: &str, id: &str) {
        let Some(gi) = self.guis.iter().position(|g| g.node == gw) else { return };
        let g = &self.guis[gi];
        let on = under(&self.fs, gw, g.pointer, |n| n.prop("tooltip").is_some_and(|t| !t.is_empty())).map(|(i, _, _)| i);
        if on.as_deref() != Some(id) || !g.menus.is_empty() || g.tip.is_some() {
            return;
        }
        let Some(n) = self.fs.scene.nodes.get(id) else { return };
        let text = n.prop("tooltip").unwrap_or("").to_string();
        let sf = g.root.scale_factor();
        // under the pointer, clear of its arrow
        let at = masonry::kurbo::Point::new(g.pointer.0 / sf, g.pointer.1 / sf + 20.0);
        self.tooltip(gi, &text, at);
    }

    /// a tooltip with text at at (logical) in window gi
    fn tooltip(&mut self, gi: usize, text: &str, at: masonry::kurbo::Point) {
        let w = NewWidget::new(masonry::layers::Tooltip::new(NewWidget::new(Label::new(text))));
        let lid = w.id();
        let g = &mut self.guis[gi];
        g.root.add_layer(w, at);
        g.layers.push((lid, "tooltip"));
        fit(g, lid, at, None);
        g.tip = Some((lid, g.pointer));
        g.window.request_redraw();
    }

    /// node id's window, and x y (the first words of s, logical pixels in the
    /// node) in it, and the rest of s
    fn placein<'a>(&self, id: &str, s: &'a str) -> Option<(usize, masonry::kurbo::Point, &'a str)> {
        let o = owner(&self.fs.scene, id);
        let gi = self.guis.iter().position(|g| g.node == o)?;
        let (x, r) = s.split_once(' ')?;
        let (y, r) = r.split_once(' ').unwrap_or((r, ""));
        let k = self.guis[gi].root.scale_factor();
        let n = self.fs.rects.get(id)?;
        let at = masonry::kurbo::Point::new(n[0] as f64 / k + x.parse::<f64>().ok()?, n[1] as f64 / k + y.parse::<f64>().ok()?);
        Some((gi, at, r))
    }

    /// popup "menu x y": menu node menu opened at x y in node id
    fn popup(&mut self, id: &str, s: &str) {
        let Some((m, at)) = s.split_once(' ') else { return };
        let Some((gi, at, _)) = self.placein(id, at) else { return };
        let gw = self.guis[gi].node.clone();
        untip(&mut self.guis[gi]);
        self.openmenu(&gw, m, Some(id), at, 0, false, false);
    }

    /// tip "x y text": text shown at x y in node id; empty: gone
    fn tip(&mut self, id: &str, s: &str) {
        let o = owner(&self.fs.scene, id);
        if let Some(g) = self.guis.iter_mut().find(|g| g.node == o) {
            untip(g);
        }
        if let Some((gi, at, text)) = self.placein(id, s).filter(|p| !p.2.is_empty()) {
            self.tooltip(gi, text, at);
        }
    }

    /// what a menu of window node gw tells (menu.rs): an item picked (click
    /// item), a submenu to open or close, a menu to close
    fn chose(&mut self, gw: &str, c: menu::Chose) {
        let Some(gi) = self.guis.iter().position(|g| g.node == gw) else { return };
        match c {
            menu::Chose::Pick(item) => {
                self.closemenus(gi, 0);
                self.event(format!("click {item}"));
            }
            menu::Chose::Hot { depth, sub: Some((m, at)), keys } => {
                if self.guis[gi].menus.get(depth + 1).is_some_and(|o| o.node == m) {
                    self.closemenus(gi, depth + 2);
                } else {
                    self.openmenu(gw, &m, None, at, depth + 1, keys, false);
                }
            }
            menu::Chose::Hot { depth, sub: None, .. } => self.closemenus(gi, depth + 1),
            menu::Chose::Close(d) => self.closemenus(gi, d),
        }
    }

    /// what the clients changed, into the widgets
    fn apply_changes(&mut self, el: &ActiveEventLoop) {
        let changes = std::mem::take(&mut self.fs.changes);
        for ch in &changes {
            ch.created.iter().for_each(|id| self.fs.canvases.forget(id));
            ch.props.iter().for_each(|id| self.fs.canvases.changed(id));
        }
        if self.guis.is_empty() {
            return;
        }
        let before = self.ids.widget.clone();
        self.apply(el, changes);
        // a node's cursor set, changed or gone under the pointer
        for g in self.guis.iter_mut() {
            recursor(&self.fs, g);
        }
        // a menu open that changed (or went): closed, the ones in it too
        for gi in 0..self.guis.len() {
            let sc = &self.fs.scene;
            if let Some(d) = self.guis[gi].menus.iter().position(|o| menusig(sc, &o.node).as_ref() != Some(&o.sig)) {
                self.closemenus(gi, d);
            }
        }
        self.textstyles(&before);
    }

    /// the text styles of the nodes whose widgets are new since before (made,
    /// made again: moved, their window remade): Masonry's text widgets take
    /// them only when made (the props' changes: apply's edit)
    fn textstyles(&mut self, before: &HashMap<String, WidgetId>) {
        let sc = &self.fs.scene;
        for (id, &wid) in &self.ids.widget {
            if before.get(id) == Some(&wid) {
                continue;
            }
            let Some(n) = sc.nodes.get(id) else { continue };
            if !TEXTPROPS.iter().any(|k| n.prop(k).is_some()) {
                continue;
            }
            let o = owner(sc, id);
            if let Some(g) = self.guis.iter_mut().find(|g| g.node == o) {
                g.root.edit_widget(wid, |mut w| styletext(&mut w, n.kind, n));
            }
        }
    }

    fn apply(&mut self, el: &ActiveEventLoop, changes: Vec<scene::Change>) {
        let mut structure = false;
        let mut created = BTreeSet::new();
        let mut props = Vec::new();
        for ch in changes {
            if let Some(t) = &ch.title {
                if let Some(g) = self.gui(ROOT) {
                    g.window.set_title(t);
                }
            }
            structure |= ch.structure;
            created.extend(ch.created);
            props.extend(ch.props);
        }
        // kinds whose widgets cannot take or give up a child (zstack, stack,
        // radiogroup): made again when their children change, and so those
        // they are in that cannot either
        if structure {
            let sc = &self.fs.scene;
            let again = |k: Kind| matches!(k, Kind::ZStack | Kind::Stack | Kind::RadioGroup);
            for (id, n) in &sc.nodes {
                if again(n.kind) && self.ids.shown.get(id).is_some_and(|old| *old != laid(sc, id)) {
                    created.insert(id.clone());
                    let mut p = n.parent.clone();
                    while let Some(pid) = p {
                        match sc.nodes.get(&pid) {
                            Some(pn) if again(pn.kind) => {
                                created.insert(pid.clone());
                                p = pn.parent.clone();
                            }
                            _ => break,
                        }
                    }
                }
            }
        }
        // the shape first: the nodes made have their properties already; the
        // windows as the window nodes are (made, gone), then each one's widgets
        if structure {
            // what the widgets hold that the scene does not, and which node
            // has the focus in each window: given back to the widgets made anew
            let mut kept = Vec::new();
            let mut focused = Vec::new();
            for g in &self.guis {
                if let Some(n) = g.root.focused_widget().and_then(|f| self.ids.node.get(&f)) {
                    if let Some(&w) = self.ids.widget.get(n) {
                        focused.push((n.clone(), w));
                    }
                }
                for (id, &w) in &self.ids.widget {
                    let Some(n) = self.fs.scene.nodes.get(id) else { continue };
                    if let Some(h) = held(&g.root, n.kind, w) {
                        kept.push((id.clone(), w, h));
                    }
                }
            }
            self.windows(el);
            let (sc, ids) = (&self.fs.scene, &mut self.ids);
            for g in self.guis.iter_mut() {
                sync(&mut g.root, sc, ids, &created, &g.node.clone());
            }
            // (the root's sync dropped the nodes gone; the windows' ids stay)
            // the layers of the windows gone with them
            let sc = &self.fs.scene;
            self.fs.layers.retain(|w, _| w == ROOT || sc.nodes.get(w).is_some_and(|n| n.kind == Kind::Window));
            for (id, old, h) in kept {
                let Some(&w) = self.ids.widget.get(&id) else { continue };
                if w != old && !created.contains(&id) {
                    if let Some(g) = self.gui_of(&id) {
                        give(&mut g.root, w, h);
                    }
                }
            }
            for (id, old) in focused {
                let Some(&w) = self.ids.widget.get(&id) else { continue };
                if w != old {
                    if let Some(g) = self.gui_of(&id) {
                        if let Some(f) = focusable(&g.root, w) {
                            g.root.focus_on(Some(f));
                        }
                    }
                }
            }
        }
        {
            // what the new nodes show: where their animations start from
            for id in &created {
                if let Some(n) = self.fs.scene.nodes.get(id) {
                    for k in animated(n.kind) {
                        if let Some(v) = n.num(k) {
                            self.shownv.insert((id.clone(), *k), v);
                        }
                    }
                }
            }
            self.shownv.retain(|(id, _), _| self.fs.scene.nodes.contains_key(id));
            self.anims.retain(|(id, _), _| self.fs.scene.nodes.contains_key(id));
            let mut remake = Vec::new();
            let focus = props.clone();
            for id in props {
                if created.contains(&id) {
                    continue;
                }
                let Some(n) = self.fs.scene.nodes.get(&id) else { continue };
                if n.kind == Kind::Window || id == ROOT {
                    // a window's size (the root's, a window node's), a window
                    // node's title, place; another role or modal: made anew
                    let n = n.clone();
                    if let Some(g) = self.guis.iter_mut().find(|g| g.node == id) {
                        if let Some(&room) = self.ids.room.get(&id) {
                            g.root.edit_widget(room, |mut w| {
                                w.insert_prop(margin(&n));
                            });
                        }
                        asksize(g, &n);
                        if n.kind == Kind::Window {
                            g.window.set_title(n.prop("title").unwrap_or(&id));
                            let k = winkind(&n);
                            if (&k.0, k.1) != (&g.kind.0, g.kind.1) {
                                remake.push(id.clone());
                            } else if k.2 != g.kind.2 {
                                if let Some((x, y)) = k.2 {
                                    g.window.set_outer_position(winit::dpi::LogicalPosition::new(x, y));
                                }
                                g.kind.2 = k.2;
                            }
                        }
                    }
                    if n.kind == Kind::Window {
                        continue;
                    }
                }
                let Some(&wid) = self.ids.widget.get(&id) else { continue };
                let text = n.prop("text").unwrap_or("").to_string();
                let (kind, mut n) = (n.kind, n.clone());
                // animate: an animated property goes there from where it is shown,
                // a frame at a time (tick); the widget keeps that for now
                let ms = n.num("animate").filter(|m| *m > 0.0);
                for k in animated(kind) {
                    let Some(to) = n.num(k) else { continue };
                    let key = (id.clone(), *k);
                    let now = self.anims.get(&key).map(|a| a.from + (a.to - a.from) * ease(a)).or(self.shownv.get(&key).copied());
                    match (ms, now) {
                        (Some(ms), Some(from)) if from != to => {
                            self.anims.insert(key, Anim { from, to, start: std::time::Instant::now(), secs: ms / 1000.0 });
                            n.props.insert(k.to_string(), format!("{from}"));
                        }
                        _ => {
                            self.anims.remove(&key);
                            self.shownv.insert(key, to);
                        }
                    }
                }
                let o = owner(&self.fs.scene, &id);
                let nkids = laid(&self.fs.scene, &id).len(); // the children laid out
                let Some(g) = self.guis.iter_mut().find(|g| g.node == o) else { continue };
                let pick = pickof(&self.fs.scene, &id, &self.ids);
                if kind == Kind::List {
                    // selected or selectable changed: its children's backgrounds
                    restylekids(g, &self.fs.scene, &self.ids, &id);
                }
                g.root.edit_widget(wid, |mut w| {
                    restyle(&mut w, &n, pick);
                    styletext(&mut w, kind, &n);
                    match kind {
                    Kind::Label => Label::set_text(&mut w.downcast::<Label>(), text),
                    Kind::Button => {
                        let mut b = w.downcast::<Button>();
                        let mut child = Button::child_mut(&mut b);
                        Label::set_text(&mut child.downcast::<Label>(), text);
                    }
                    Kind::TextBox => {
                        let mut t = w.downcast::<TextInput>();
                        let mut area = TextInput::text_mut(&mut t);
                        let text = shown(&n, &text);
                        if area.widget.text().to_string() != text {
                            TextArea::reset_text(&mut area, &text);
                        }
                        TextArea::set_read_only(&mut area, n.prop("readonly") == Some("1"));
                        drop(area);
                        if let Some(p) = n.prop("placeholder") {
                            TextInput::set_placeholder(&mut t, p.to_string());
                        }
                    }
                    Kind::CheckBox => {
                        let mut c = w.downcast::<Checkbox>();
                        Checkbox::set_checked(&mut c, n.prop("checked") == Some("1"));
                        Checkbox::set_text(&mut c, text.into());
                    }
                    Kind::Progress => ProgressBar::set_progress(
                        &mut w.downcast::<ProgressBar>(),
                        n.num("value").map(|v| v.clamp(0.0, 1.0)),
                    ),
                    Kind::Slider => {
                        let mut s = w.downcast::<Slider>();
                        let (lo, hi) = range(n.num("min").unwrap_or(0.0), n.num("max").unwrap_or(1.0));
                        Slider::set_range(&mut s, lo, hi);
                        if let Some(v) = n.num("value") {
                            Slider::set_value(&mut s, v);
                        }
                    }
                    Kind::Box => {
                        let mut b = w.downcast::<SizedBox>();
                        if let Some(x) = len(n.num("width")) {
                            SizedBox::set_width(&mut b, x);
                        }
                        if let Some(y) = len(n.num("height")) {
                            SizedBox::set_height(&mut b, y);
                        }
                    }
                    Kind::Column | Kind::Row => {
                        let mut f = w.downcast::<Flex>();
                        Flex::set_cross_axis_alignment(&mut f, match n.prop("align") {
                            Some("center") => CrossAxisAlignment::Center,
                            Some("end") => CrossAxisAlignment::End,
                            Some("stretch") => CrossAxisAlignment::Stretch,
                            _ => CrossAxisAlignment::Start,
                        });
                        match len(n.num("gap")) {
                            Some(g) => {
                                f.insert_prop(Gap::new(g));
                            }
                            None => {
                                f.remove_prop::<Gap>();
                            }
                        }
                    }
                    Kind::Image => {
                        let mut i = w.downcast::<Image>();
                        Image::set_image_data(&mut i, picture(&self.fs.scene, &id));
                        Image::set_alt_text(&mut i, n.prop("alt").map(str::to_string));
                    }
                    Kind::Select => {
                        let mut sl = w.downcast::<Selector>();
                        let opts = options(&n);
                        let sel = n.num("selected").map(|v| v as usize).unwrap_or(0).min(opts.len().saturating_sub(1));
                        Selector::set_options(&mut sl, opts);
                        Selector::select_option(&mut sl, sel);
                    }
                    Kind::Switch => Switch::set_on(&mut w.downcast::<Switch>(), n.prop("checked") == Some("1")),
                    Kind::Grid => {
                        let mut gr = w.downcast::<Grid>();
                        let cols = gridcols(&n);
                        for j in 0..nkids {
                            Grid::set_params(&mut gr, j, gridpos(j, cols));
                        }
                        Grid::set_columns(&mut gr, vec![GridTrackSize::FRACTION; cols]);
                        Grid::set_rows(&mut gr, vec![GridTrackSize::FRACTION; nkids.div_ceil(cols).max(1)]);
                    }
                    Kind::Align => Align::set_alignment(&mut w.downcast::<Align>(), unitpoint(n.prop("align"))),
                    Kind::ZStack => ZStack::set_alignment(&mut w.downcast::<ZStack>(), unitpoint(n.prop("align"))),
                    Kind::Stack => {
                        let a = n.num("active").map_or(0, |a| a.max(0.0) as usize).min(nkids.saturating_sub(1));
                        IndexedStack::set_active_child(&mut w.downcast::<IndexedStack>(), a);
                    }
                    Kind::Split => {
                        let mut sp = w.downcast::<Split<dyn Widget, dyn Widget>>();
                        let axis = if n.prop("axis") == Some("vertical") { Axis::Vertical } else { Axis::Horizontal };
                        Split::set_split_axis(&mut sp, axis);
                        if let Some(f) = n.num("fraction") {
                            Split::set_split_point(&mut sp, SplitPoint::Fraction(f.clamp(0.0, 1.0)));
                        }
                        Split::set_draggable(&mut sp, n.prop("draggable") != Some("0"));
                    }
                    Kind::Badge => {
                        let t = n.num("count").map_or(text.clone(), |c| format!("{}", c.max(0.0) as u32));
                        Badge::set_child(&mut w.downcast::<Badge>(), NewWidget::new(Label::new(t)));
                    }
                    Kind::Badged => {
                        let mut b = w.downcast::<Badged>();
                        match n.prop("badge") {
                            Some(t) => Badged::set_badge(&mut b, NewWidget::new(Badge::with_text(t.to_string()))),
                            None => Badged::clear_badge(&mut b),
                        }
                        Badged::set_badge_placement(&mut b, placement(n.prop("placement")));
                    }
                    Kind::Collapse => {
                        let mut c = w.downcast::<CollapsePanel>();
                        CollapsePanel::set_collapsed(&mut c, n.prop("collapsed") == Some("1"));
                        CollapsePanel::set_text(&mut c, text.into());
                    }
                    Kind::Prose => {
                        let mut pr = w.downcast::<Prose>();
                        let mut area = Prose::text_mut(&mut pr);
                        if area.widget.text().to_string() != text {
                            TextArea::reset_text(&mut area, &text);
                        }
                    }
                    Kind::Radio => {
                        let mut r = w.downcast::<RadioButton>();
                        RadioButton::set_checked(&mut r, n.prop("checked") == Some("1"));
                        RadioButton::set_text(&mut r, text.into());
                    }
                    Kind::Stepper => {
                        let mut st = w.downcast::<StepInput<f64>>();
                        let (v, step, lo, hi) = stepnums(&n);
                        StepInput::set_bounds(&mut st, lo, hi);
                        StepInput::set_step(&mut st, step);
                        StepInput::set_base(&mut st, v);
                        StepInput::set_wrap(&mut st, n.prop("wrap") == Some("1"));
                    }
                    Kind::Svg => Svg::set_tree(&mut w.downcast::<Svg>(), svgtree(&self.fs.scene, &id)),
                    Kind::TextArea => {
                        let mut t = w.downcast::<TextInput>();
                        let mut area = TextInput::text_mut(&mut t);
                        if area.widget.text().to_string() != text {
                            TextArea::reset_text(&mut area, &text);
                        }
                        TextArea::set_read_only(&mut area, n.prop("readonly") == Some("1"));
                        drop(area);
                        if let Some(p) = n.prop("placeholder") {
                            TextInput::set_placeholder(&mut t, p.to_string());
                        }
                    }
                    Kind::VarLabel => {
                        let mut v = w.downcast::<VariableLabel>();
                        VariableLabel::set_text(&mut v, text);
                        let ms = n.num("animate").filter(|m| *m > 0.0).unwrap_or(0.0).min(3_600_000.0) as f32;
                        VariableLabel::set_target_weight(&mut v, weight(&n), ms);
                    }
                    Kind::Pages => {
                        let mut pg = w.downcast::<Pagination>();
                        let count = n.num("count").map_or(1, |c| c.max(1.0) as usize);
                        Pagination::set_page_count(&mut pg, count);
                        Pagination::set_active_page(&mut pg, n.num("page").map_or(0, |p| p.max(0.0) as usize).min(count - 1));
                    }
                    Kind::Canvas => canvas::CanvasView::set(&mut w.downcast::<canvas::CanvasView>(), &n),
                    Kind::Scroll | Kind::List | Kind::Divider | Kind::Spinner | Kind::RadioGroup | Kind::Window | Kind::Menu | Kind::Item => {}
                    }
                });
            }
            // focus 1: the keyboard's focus to the node's widget, once (the
            // property is not kept: set again, it takes the focus again)
            let want: Vec<String> = focus.into_iter().chain(created.iter().cloned()).collect();
            // reveal 1: the node scrolled into view, once, as focus
            for id in &want {
                let Some(n) = self.fs.scene.nodes.get_mut(id) else { continue };
                // a canvas' client opens a menu, shows a text at a place in it
                // (once each)
                let (menu, tip) = (n.props.remove("popup"), n.props.remove("tip"));
                if let Some(m) = menu {
                    self.popup(id, &m);
                }
                if let Some(t) = tip {
                    self.tip(id, &t);
                }
                let Some(n) = self.fs.scene.nodes.get_mut(id) else { continue };
                if n.props.remove("reveal").as_deref() == Some("1") && !self.reveal(id) {
                    self.reveals.retain(|r| r.0 != *id);
                    self.reveals.push((id.clone(), 4));
                }
            }
            for id in want {
                if self.fs.scene.nodes.get(&id).and_then(|n| n.prop("focus")) != Some("1") {
                    continue;
                }
                if let Some(n) = self.fs.scene.nodes.get_mut(&id) {
                    n.props.remove("focus");
                }
                // a window's (the root's, a window node's): its window current
                if let Some(g) = self.guis.iter().find(|g| g.node == id) {
                    g.window.focus_window();
                    continue;
                }
                let Some(&wid) = self.ids.widget.get(&id) else { continue };
                let o = owner(&self.fs.scene, &id);
                if let Some(g) = self.guis.iter_mut().find(|g| g.node == o) {
                    // the widget that takes it: the node's, or the first in it
                    // (a text box's is its text area, inside)
                    let wid = focusable(&g.root, wid).unwrap_or(wid);
                    if !g.root.focus_on(Some(wid)) {
                        eprintln!("ui: focus {id}: it takes no focus");
                    }
                }
            }
            // the windows of another role or modal made anew (wsys sets them
            // when a window is made), the window nodes in them too (their
            // parent window goes)
            if !remake.is_empty() {
                let sc = &self.fs.scene;
                self.guis.retain(|g| g.node == ROOT || !remake.iter().any(|r| within(sc, &g.node, r)));
                self.windows(el);
            }
        }
        for g in &self.guis {
            g.window.request_redraw();
        }
    }

    /// what the widgets did: events for the clients, the scene kept as it is shown
    fn signals(&mut self, el: &ActiveEventLoop) {
        while let Ok((node, s)) = self.signals.try_recv() {
            if self.debug {
                eprintln!("ui: signal {node} {s:?}");
            }
            match s {
                RenderRootSignal::Action(a, _) if a.is::<menu::Chose>() => {
                    if let Ok(c) = a.downcast::<menu::Chose>() {
                        self.chose(&node, *c);
                    }
                }
                RenderRootSignal::Action(a, wid) => {
                    self.action(a, wid);
                    // a list made widgets: the nodes waiting for them revealed
                    // (a few actions on, not for ever: the list would be
                    // scrolled back to it after the user scrolled away)
                    if !self.reveals.is_empty() {
                        let pending = std::mem::take(&mut self.reveals);
                        for (id, left) in pending {
                            if left > 1 && self.fs.scene.nodes.contains_key(&id) && !self.reveal(&id) {
                                self.reveals.push((id, left - 1));
                            }
                        }
                    }
                }
                // while something moves its frames are paced: a widget changed by
                // the last one is drawn with the next (else each frame asked at once)
                RenderRootSignal::RequestRedraw if self.lastframe.is_some() => self.another(),
                RenderRootSignal::RequestRedraw => {
                    if let Some(g) = self.guis.iter().find(|g| g.node == node) {
                        g.window.request_redraw();
                    }
                }
                RenderRootSignal::RequestAnimFrame => self.another(),
                RenderRootSignal::SetCursor(c) => {
                    if let Some(g) = self.guis.iter_mut().find(|g| g.node == node) {
                        g.wcursor = c;
                        recursor(&self.fs, g);
                    }
                }
                RenderRootSignal::ClipboardStore(s) => {
                    let _ = p9win::set_snarf(&s);
                }
                RenderRootSignal::SetTitle(t) => {
                    if let Some(g) = self.guis.iter().find(|g| g.node == node) {
                        g.window.set_title(&t);
                    }
                }
                RenderRootSignal::Exit => el.exit(),
                // Masonry's layers (a select's list, a tooltip): the driver makes
                // them, else they never come (they are drawn as the window's
                // overlays, paint below)
                RenderRootSignal::NewLayer(kind, root, pos) => {
                    if let Some(g) = self.guis.iter_mut().find(|g| g.node == node) {
                        let k = match kind {
                            LayerType::Selector { .. } => "select",
                            LayerType::Tooltip(_) => "tooltip",
                            _ => "other",
                        };
                        g.layers.push((root.id(), k));
                        g.root.add_layer(root, pos);
                        g.window.request_redraw();
                    }
                }
                RenderRootSignal::RemoveLayer(id) => {
                    if let Some(g) = self.guis.iter_mut().find(|g| g.node == node) {
                        g.layers.retain(|l| l.0 != id);
                        g.root.remove_layer(id);
                        g.window.request_redraw();
                    }
                }
                RenderRootSignal::RepositionLayer(id, pos) => {
                    if let Some(g) = self.guis.iter_mut().find(|g| g.node == node) {
                        g.root.reposition_layer(id, pos);
                        g.window.request_redraw();
                    }
                }
                _ => {}
            }
        }
    }

    /// the pictures of the canvases changed (written, their widgets made
    /// anew) to their widgets; canvases asked to be drawn anew
    fn canvases(&mut self) {
        if self.guis.is_empty() {
            return;
        }
        for (id, n) in &self.fs.scene.nodes {
            if n.kind != Kind::Canvas {
                continue;
            }
            // (one in a canvas has no widget)
            let Some(&w) = self.ids.widget.get(id) else { continue };
            match self.canvas.get_mut(id) {
                Some(c) if c.widget == w => continue,
                Some(c) => c.widget = w,
                None => _ = self.canvas.insert(id.clone(), CanvasState { widget: w, size: (0.0, 0.0, 0.0), pending: false }),
            }
            self.fs.canvases.dirty.insert(id.clone(), None);
        }
        let sc = &self.fs.scene;
        self.canvas.retain(|id, _| sc.nodes.contains_key(id));
        self.fs.canvases.retain(sc);
        for (id, part) in std::mem::take(&mut self.fs.canvases.dirty) {
            let Some(c) = self.canvas.get_mut(&id) else { continue };
            let o = owner(&self.fs.scene, &id);
            let Some(g) = self.guis.iter_mut().find(|g| g.node == o) else { continue };
            let p = self.fs.canvases.picture(&id, &self.fs.scene);
            g.root.edit_widget(c.widget, |mut w| canvas::CanvasView::show(&mut w.downcast::<canvas::CanvasView>(), p, part));
            c.pending = true;
            g.window.request_redraw();
        }
        for id in std::mem::take(&mut self.fs.canvases.asks) {
            self.event(format!("redraw {id}"));
        }
    }

    /// after a frame of window gi: its canvases' sizes when they changed, and
    /// drawn id for those whose last picture it shows
    fn canvas_shown(&mut self, gi: usize) {
        let g = &self.guis[gi];
        let scale = g.root.scale_factor();
        let (mut sizes, mut drawn) = (Vec::new(), Vec::new());
        for (id, c) in &mut self.canvas {
            if owner(&self.fs.scene, id) != g.node {
                continue;
            }
            let Some(w) = g.root.get_widget(c.widget) else { continue };
            let s = w.ctx().content_box().size();
            if c.size != (s.width, s.height, scale) {
                c.size = (s.width, s.height, scale);
                sizes.push((id.clone(), c.size));
            }
            if std::mem::take(&mut c.pending) {
                drawn.push(id.clone());
            }
        }
        for (id, (w, h, k)) in sizes {
            if rawinput(&self.fs.scene, &id) {
                let r = self.fs.latest(&format!("input {id} size "), &format!("{} {} {k}", canvas::num(w), canvas::num(h)));
                self.send(r);
            }
        }
        for id in drawn {
            self.event(format!("drawn {id}"));
        }
    }

    /// a step of the wheel over a canvas with input 1: its client's; whether it was
    fn canvas_wheel(&mut self, gi: usize, event: &WinitWindowEvent, popup: bool) -> bool {
        let WinitWindowEvent::MouseWheel { delta, .. } = event else { return false };
        if popup {
            return false;
        }
        let g = &self.guis[gi];
        let Some((id, x, y)) = self.canvas_at(gi, g.pointer) else { return false };
        let k = g.root.scale_factor();
        let (dx, dy) = match delta {
            winit::event::MouseScrollDelta::LineDelta(x, y) => (*x as f64 * WHEELLINE, *y as f64 * WHEELLINE),
            winit::event::MouseScrollDelta::PixelDelta(p) => (p.x / k, p.y / k),
        };
        // positive: towards the contents' end
        let r = self.fs.wheel(&id, -dx, -dy, x, y, &modnames(self.mods));
        self.send(r);
        true
    }

    /// the canvas with input 1 of window gi at p (its pixels), p in it
    /// (logical); none under a widget laid over it
    fn canvas_at(&self, gi: usize, p: (f64, f64)) -> Option<(String, f64, f64)> {
        let g = &self.guis[gi];
        let k = g.root.scale_factor();
        let hit = g.root.get_layer_root(0).find_widget_under_pointer(masonry::kurbo::Point::new(p.0 / k, p.1 / k))?.id();
        let id = self.ids.node.get(&hit).filter(|id| rawinput(&self.fs.scene, id))?;
        let r = self.fs.rects.get(id)?;
        Some((id.clone(), (p.0 - r[0] as f64) / k, (p.1 - r[1] as f64) / k))
    }

    /// the pointer's events of the canvases with input 1 in window gi: down,
    /// drag and up (a button pressed on one: its, wherever the pointer goes),
    /// move, leave
    fn canvas_pointer(&mut self, gi: usize, event: &WinitWindowEvent, popup: bool) {
        let m = modnames(self.mods);
        let k = self.guis[gi].root.scale_factor();
        if self.guis[gi].grab.as_ref().is_some_and(|h| !rawinput(&self.fs.scene, &h.0)) {
            self.guis[gi].grab = None; // the node gone meanwhile
        }
        let at = |p: (f64, f64), o: (f64, f64)| format!("{} {}", canvas::num((p.0 - o.0) / k), canvas::num((p.1 - o.1) / k));
        match event {
            WinitWindowEvent::MouseInput { state, button, .. } => {
                let b: u8 = match button {
                    winit::event::MouseButton::Left => 1,
                    winit::event::MouseButton::Middle => 2,
                    winit::event::MouseButton::Right => 3,
                    _ => return,
                };
                let p = self.guis[gi].pointer;
                if state.is_pressed() {
                    if self.guis[gi].grab.is_none() {
                        if popup {
                            return; // it closed the menu
                        }
                        let Some((id, ..)) = self.canvas_at(gi, p) else { return };
                        let r = self.fs.rects[&id];
                        self.guis[gi].grab = Some((id, 0, (r[0] as f64, r[1] as f64)));
                    }
                    let Some((id, down, o)) = &mut self.guis[gi].grab else { return };
                    *down |= 1 << b;
                    let (id, o) = (id.clone(), *o);
                    let now = std::time::Instant::now();
                    let n = match &self.lastdown {
                        Some((lid, lb, t, l, n))
                            if *lid == id && *lb == b && now.duration_since(*t) < DOUBLE && (l.0 - p.0).abs() < 4.0 && (l.1 - p.1).abs() < 4.0 =>
                        {
                            n % 3 + 1
                        }
                        _ => 1,
                    };
                    self.lastdown = Some((id.clone(), b, now, p, n));
                    self.event(format!("input {id} down {b} {n} {} {m}", at(p, o)));
                } else {
                    let Some((id, down, o)) = self.guis[gi].grab.clone() else { return };
                    if down & (1 << b) == 0 {
                        return;
                    }
                    let left = down & !(1 << b);
                    self.guis[gi].grab = (left != 0).then(|| (id.clone(), left, o));
                    let n = self.lastdown.as_ref().filter(|l| l.0 == id && l.1 == b).map_or(1, |l| l.4);
                    self.event(format!("input {id} up {b} {n} {} {m}", at(p, o)));
                }
            }
            // the buttons held are let go: their releases go elsewhere
            WinitWindowEvent::Focused(false) => {
                let p = self.guis[gi].pointer;
                if let Some((id, down, o)) = self.guis[gi].grab.take() {
                    for b in (1..=3).filter(|b| down & (1 << b) != 0) {
                        self.event(format!("input {id} up {b} 1 {} {m}", at(p, o)));
                    }
                }
            }
            WinitWindowEvent::CursorMoved { position, .. } => {
                let p = (position.x, position.y);
                if let Some((id, down, o)) = self.guis[gi].grab.clone() {
                    let b = down.trailing_zeros();
                    let r = self.fs.latest(&format!("input {id} drag {b} "), &format!("{} {m}", at(p, o)));
                    self.send(r);
                    return;
                }
                let on = if popup { None } else { self.canvas_at(gi, p) };
                self.canvas_leave(gi, on.as_ref().map(|o| o.0.as_str()));
                if let Some((id, x, y)) = on {
                    let r = self.fs.latest(&format!("input {id} move "), &format!("{} {} {m}", canvas::num(x), canvas::num(y)));
                    self.send(r);
                    self.guis[gi].over = Some(id);
                }
            }
            WinitWindowEvent::CursorLeft { .. } if self.guis[gi].grab.is_none() => self.canvas_leave(gi, None),
            _ => {}
        }
    }

    /// the canvas the pointer was on told that it left, unless it is on it still
    fn canvas_leave(&mut self, gi: usize, on: Option<&str>) {
        if self.guis[gi].over.as_deref() == on {
            return;
        }
        if let Some(o) = self.guis[gi].over.take().filter(|o| rawinput(&self.fs.scene, o)) {
            self.event(format!("input {o} leave"));
        }
    }

    /// a list's widget wants widgets for the children it is to show, no longer
    /// for others (scrolled)
    fn fetch(&mut self, id: &str, wid: WidgetId, a: ErasedAction) {
        let Ok(a) = a.downcast::<VirtualScrollAction>() else { return };
        let VirtualScrollAction::Fetch(f) = *a else { return };
        let o = owner(&self.fs.scene, id);
        let Some(g) = self.guis.iter_mut().find(|g| g.node == o) else { return };
        let (sc, ids) = (&self.fs.scene, &mut self.ids);
        if !sc.nodes.contains_key(id) {
            return;
        }
        let children = laid(sc, id);
        g.root.edit_widget(wid, |mut w| {
            let mut v = w.downcast::<VirtualScroll>();
            VirtualScroll::will_handle_action(&mut v, &f);
            let act = ids.active.get(id).cloned().unwrap_or_default();
            for (idx, (node, cw)) in act {
                if !f.target().contains(&idx) {
                    VirtualScroll::remove_child(&mut v, idx);
                    ids.forget(sc, &node, cw);
                    ids.active.entry(id.to_string()).or_default().remove(&idx);
                }
            }
            for idx in f.target().clone() {
                let have = ids.active.get(id).is_some_and(|a| a.contains_key(&idx));
                if let (false, Some(c)) = (have, children.get(idx)) {
                    let child = build(sc, c, ids);
                    let cid = child.id();
                    VirtualScroll::add_child(&mut v, idx, child);
                    ids.active.entry(id.to_string()).or_default().insert(idx, (c.clone(), cid));
                }
            }
        });
    }

    fn action(&mut self, a: ErasedAction, wid: WidgetId) {
        let Some(id) = self.ids.node.get(&wid).cloned() else { return };
        if a.is::<VirtualScrollAction>() {
            self.fetch(&id, wid, a);
            return;
        }
        let set = |fs: &mut Fs, k: &str, v: String| {
            if let Some(n) = fs.scene.nodes.get_mut(&id) {
                n.props.insert(k.to_string(), v);
            }
        };
        if a.is::<ButtonPress>() {
            // a button with a menu: it opens under it (a menu bar's)
            let sc = &self.fs.scene;
            let m = sc.nodes.get(&id).and_then(|n| n.prop("menu")).filter(|m| sc.nodes.get(*m).is_some_and(|n| n.kind == Kind::Menu));
            if let Some(m) = m.map(str::to_string) {
                let gw = owner(sc, &id);
                let at = self.gui(&gw).and_then(|g| g.root.get_widget(wid)).map(|w| w.ctx().bounding_box());
                if let Some(b) = at {
                    self.openmenu(&gw, &m, Some(&id), masonry::kurbo::Point::new(b.x0, b.y1), 0, false, false);
                }
                return;
            }
            self.event(format!("click {id}"));
        } else if a.is::<CheckboxToggled>() {
            let on = a.downcast::<CheckboxToggled>().unwrap().0;
            set(&mut self.fs, "checked", if on { "1" } else { "0" }.to_string());
            // Masonry leaves the box to its owner: shown as the scene says
            if let Some(&w) = self.ids.widget.get(&id) {
                if let Some(g) = self.gui_of(&id) {
                    g.root.edit_widget(w, |mut w| Checkbox::set_checked(&mut w.downcast::<Checkbox>(), on));
                }
            }
            self.event(format!("check {id} {}", on as u8));
        } else if a.is::<SwitchToggled>() {
            let on = a.downcast::<SwitchToggled>().unwrap().0;
            set(&mut self.fs, "checked", if on { "1" } else { "0" }.to_string());
            if let Some(&w) = self.ids.widget.get(&id) {
                if let Some(g) = self.gui_of(&id) {
                    g.root.edit_widget(w, |mut w| Switch::set_on(&mut w.downcast::<Switch>(), on));
                }
            }
            self.event(format!("check {id} {}", on as u8));
        } else if a.is::<SelectionChanged>() {
            let c = a.downcast::<SelectionChanged>().unwrap();
            set(&mut self.fs, "selected", format!("{}", c.index));
            self.event(format!("select {id} {} {}", c.index, c.selected_content));
        } else if a.is::<SliderMoved>() {
            let v = a.downcast::<SliderMoved>().unwrap().value;
            set(&mut self.fs, "value", format!("{v}"));
            self.event(format!("slide {id} {v}"));
        } else if a.is::<RadioButtonSelected>() {
            // the one on in its group (the radiogroup it is in), the others off
            let group = {
                let sc = &self.fs.scene;
                let mut p = sc.nodes.get(&id).and_then(|n| n.parent.clone());
                while let Some(pid) = p.clone() {
                    if sc.nodes.get(&pid).is_some_and(|n| n.kind == Kind::RadioGroup) {
                        break;
                    }
                    p = sc.nodes.get(&pid).and_then(|n| n.parent.clone());
                }
                p
            };
            let mut radios = vec![id.clone()];
            if let Some(gid) = group {
                let mut todo = vec![gid];
                while let Some(x) = todo.pop() {
                    if let Some(n) = self.fs.scene.nodes.get(&x) {
                        if n.kind == Kind::Radio && x != id {
                            radios.push(x.clone());
                        }
                        todo.extend(n.children.iter().cloned());
                    }
                }
            }
            for r in &radios {
                let on = *r == id;
                if let Some(n) = self.fs.scene.nodes.get_mut(r) {
                    n.props.insert("checked".to_string(), if on { "1" } else { "0" }.to_string());
                }
                if let Some(&w) = self.ids.widget.get(r) {
                    if let Some(g) = self.gui_of(r) {
                        g.root.edit_widget(w, |mut w| RadioButton::set_checked(&mut w.downcast::<RadioButton>(), on));
                    }
                }
            }
            self.event(format!("radio {id}"));
        } else if a.is::<Step<f64>>() {
            let v = a.downcast::<Step<f64>>().unwrap().value;
            set(&mut self.fs, "value", format!("{v}"));
            self.event(format!("step {id} {v}"));
        } else if a.is::<PageChanged>() {
            let pg = a.downcast::<PageChanged>().unwrap().0;
            set(&mut self.fs, "page", format!("{pg}"));
            self.event(format!("page {id} {pg}"));
        } else if a.is::<TextAction>() {
            let secret = self.fs.scene.nodes.get(&id).is_some_and(|n| n.kind == Kind::TextBox && n.prop("secret") == Some("1"));
            match *a.downcast::<TextAction>().unwrap() {
                TextAction::Changed(t) if secret => {
                    // the box shows a dot a character: what was typed, pasted or
                    // deleted is told by the dots and the cursor (unmask)
                    let o = owner(&self.fs.scene, &id);
                    let Some(gi) = self.guis.iter().position(|g| g.node == o) else { return };
                    let sel = self.guis[gi]
                        .root
                        .get_widget(wid)
                        .and_then(|w| w.downcast::<TextArea<true>>().map(|a| a.inner().selection_byte_range()))
                        .unwrap_or(t.len()..t.len());
                    let chars = |b: usize| t[..b.min(t.len())].chars().count();
                    let old = self.fs.scene.nodes.get(&id).and_then(|n| n.prop("text")).unwrap_or("").to_string();
                    let real = unmask(&old, &t, chars(sel.end));
                    self.event(format!("text {id} {}", scene::evquote(&real)));
                    set(&mut self.fs, "text", real.clone());
                    // dots again, the cursor and selection where they were
                    let (a, b) = (chars(sel.start) * DOT.len_utf8(), chars(sel.end) * DOT.len_utf8());
                    self.guis[gi].root.edit_widget(wid, |mut w| {
                        let mut area = w.downcast::<TextArea<true>>();
                        TextArea::reset_text(&mut area, &dots(&real));
                        TextArea::<true>::select_byte_range(&mut area, a, b);
                    });
                }
                TextAction::Changed(t) => {
                    self.event(format!("text {id} {}", scene::evquote(&t)));
                    set(&mut self.fs, "text", t);
                }
                TextAction::Entered(_) if secret => {
                    let real = self.fs.scene.nodes.get(&id).and_then(|n| n.prop("text")).unwrap_or("").to_string();
                    self.event(format!("enter {id} {}", scene::evquote(&real)));
                }
                TextAction::Entered(t) => self.event(format!("enter {id} {}", scene::evquote(&t))),
                TextAction::Cancelled => {}
            }
        }
    }

    /// the animations a frame on; the done ones end where they were going
    fn tick(&mut self) {
        let mut done = Vec::new();
        for ((id, k), a) in &self.anims {
            let (Some(n), Some(&wid)) = (self.fs.scene.nodes.get(id), self.ids.widget.get(id)) else {
                done.push((id.clone(), *k));
                continue;
            };
            let t = a.start.elapsed().as_secs_f64() / a.secs;
            let v = if t >= 1.0 { a.to } else { a.from + (a.to - a.from) * ease(a) };
            let kind = n.kind;
            let o = owner(&self.fs.scene, id);
            if let Some(g) = self.guis.iter_mut().find(|g| g.node == o) {
                g.root.edit_widget(wid, |w| setnum(w, kind, k, v));
            }
            self.shownv.insert((id.clone(), *k), v);
            if t >= 1.0 {
                done.push((id.clone(), *k));
            }
        }
        for d in done {
            self.anims.remove(&d);
        }
    }

    /// window gi's frame (the frame paces what moves in all windows)
    fn redraw(&mut self, gi: usize) {
        let a0 = allocs::now();
        self.tick();
        let Some(g) = self.guis.get_mut(gi) else { return };
        if g.hidden {
            return;
        }
        let size = g.window.inner_size();
        let (Some(w), Some(h)) = (NonZeroU32::new(size.width), NonZeroU32::new(size.height)) else {
            return;
        };
        // the wheel's part for this frame, at the pointer (as the wheel's event)
        let (wx, wy) = g.wheel;
        if wx != 0.0 || wy != 0.0 {
            // a part of what is left, whole pixels, at least one; the last bit as it is
            let part = |v: f64| match v {
                v if v.abs() <= 1.0 => v,
                v => match (v * WHEELPART).round() {
                    0.0 => v.signum(),
                    p => p,
                },
            };
            let (px, py) = (part(wx), part(wy));
            g.wheel = (wx - px, wy - py);
            let ev = WinitWindowEvent::MouseWheel {
                device_id: winit::event::DeviceId::dummy(),
                delta: winit::event::MouseScrollDelta::PixelDelta(winit::dpi::PhysicalPosition::new(px, py)),
                phase: winit::event::TouchPhase::Moved,
            };
            if let Some(WindowEventTranslation::Pointer(p)) = g.reducer.reduce(g.root.scale_factor(), &ev) {
                g.root.handle_pointer_event(p);
            }
        }
        // Masonry's animations: the time since the last frame of something moving
        // (not more than a few frames' worth after a pause)
        let now = std::time::Instant::now();
        if g.root.needs_anim() {
            let dt = self.lastframe.map_or(FRAME, |t| now.duration_since(t).min(FRAME * 4));
            g.root.handle_window_event(WindowEvent::AnimFrame(dt));
        }
        let first = self.fs.frames < 2;
        if first {
            mark("frame: layout");
        }
        let (layers, _access) = g.root.redraw();
        let a1 = allocs::now();
        if first {
            mark("frame: scene");
        }
        let overlays: Vec<_> = layers
            .overlay_layers()
            .filter_map(|l| match &l.kind {
                VisualLayerKind::Scene(scene) => Some(ImagingLayer { scene, transform: l.transform }),
                _ => None,
            })
            .collect();
        let Some(root) = layers.root_layer() else { return };
        let VisualLayerKind::Scene(base) = &root.kind else { return };
        let scale = g.root.scale_factor();
        // only what changed (Masonry's damage, in the window's pixels), when the
        // picture shown is the window's size and background; nothing if nothing did
        let (fw, fh) = (w.get(), h.get());
        let damage = g.root.take_damage();
        let same = g.drawn == Some((fw, fh, g.background.components));
        let part = match damage {
            _ if !same => Some(None),
            None => None,
            Some(None) => Some(None),
            Some(Some(r)) => {
                // a pixel more around it (antialiasing reaches past the boxes)
                let x0 = ((r.x0 * scale).floor() as i64 - 1).clamp(0, fw as i64) as u32;
                let y0 = ((r.y0 * scale).floor() as i64 - 1).clamp(0, fh as i64) as u32;
                let x1 = ((r.x1 * scale).ceil() as i64 + 1).clamp(0, fw as i64) as u32;
                let y1 = ((r.y1 * scale).ceil() as i64 + 1).clamp(0, fh as i64) as u32;
                if x1 <= x0 || y1 <= y0 {
                    None
                } else if (x1 - x0) as u64 * (y1 - y0) as u64 * 2 > fw as u64 * fh as u64 {
                    Some(None) // most of it: all of it at once
                } else {
                    Some(Some((x0, y0, x1 - x0, y1 - y0)))
                }
            }
        };
        if let Some(part) = part {
            let frame = PreparedFrame::new(fw, fh, scale, g.background, base, &overlays);
            if g.painter.paint(frame, fw, fh, part) {
                g.drawn = Some((fw, fh, g.background.components));
                g.missed = 0;
                self.fs.frames += 1;
            } else {
                // what changed is not in the window (the damage is taken): all of
                // it again, at once a few times, then with the next change
                g.drawn = None;
                g.missed += 1;
                if g.missed <= MISSED {
                    g.window.request_redraw();
                }
            }
            let a2 = allocs::now();
            // the allocations of each frame (Plan 9's pool: one lock for all
            // procs): Masonry's, the painter's
            if timing() {
                mark(&format!(
                    "frame {} allocs: masonry {} ({} KB), paint {} ({} KB), part {:?}",
                    self.fs.frames,
                    a1.0 - a0.0,
                    (a1.1 - a0.1) / 1024,
                    a2.0 - a1.0,
                    (a2.1 - a1.1) / 1024,
                    part
                ));
            }
            if first {
                mark(&format!("frame {} painted", self.fs.frames));
            }
            registerlater(&mut self.laterfonts, g);
        }
        // the GPU's device lost (gpu(4)'s driver killed and started again):
        // a painter anew, on the GPU if it is back, else on the processor and
        // the GPU tried again every 2 s (as wsys' compositor does)
        let retry = g.gpuretry.is_some_and(|t| std::time::Instant::now() >= t);
        if g.painter.lost() || retry {
            // lost again soon after the last loss (an out of memory that is
            // real, a driver that keeps failing): the processor, the GPU tried
            // again later and later, not a new GPU painter every frame
            let now = std::time::Instant::now();
            let mut n = 0;
            if g.painter.lost() {
                n = match g.gpuloss {
                    Some((t, k)) if now.duration_since(t) < std::time::Duration::from_secs(10) => k + 1,
                    _ => 0,
                };
                g.gpuloss = Some((now, n));
            }
            let cpu = self.cpu || (n > 0 && !retry);
            let (p, name) = Painter::new(&g.window, cpu, self.device.clone());
            if let Some(d) = p.device() {
                self.device = Some(d);
            }
            let gpu = p.gpu();
            g.painter = p;
            g.drawn = None;
            g.window.request_redraw();
            if g.node == ROOT {
                self.fs.renderer = name.clone();
            }
            eprintln!("ui: {} the GPU's loss: {name}", if retry { "again after" } else { "after" });
            if gpu || self.cpu {
                g.gpuretry = None;
            } else {
                let k = g.gpuloss.map_or(0, |l| l.1);
                let wait = std::time::Duration::from_secs((2u64 << k.min(5)).min(60));
                if k > 0 {
                    eprintln!("ui: the GPU lost {} times in a row: on the processor, the GPU again in {} s", k + 1, wait.as_secs());
                }
                g.gpuretry = Some(now + wait);
                let proxy = self.proxy.clone();
                std::thread::spawn(move || {
                    std::thread::sleep(wait);
                    let _ = proxy.send_event(UserEvent::GpuRetry);
                });
            }
        }
        // something moving: another frame, a FRAME after this one began
        let moving = !self.anims.is_empty() || g.root.needs_anim() || g.wheel != (0.0, 0.0);
        self.lastframe = moving.then_some(now);
        // where each node is now, for nodes/id/rect: in the window's pixels
        // (Masonry's are logical: times the scale)
        // (each window its nodes': those of this window anew, the other windows' kept)
        let sc = &self.fs.scene;
        let node = g.node.clone();
        self.fs.rects.retain(|id, _| sc.nodes.contains_key(id) && owner(sc, id) != node);
        for (id, wid) in &self.ids.widget {
            if let Some(w) = g.root.get_widget(*wid) {
                let b = w.ctx().bounding_box();
                let px = |v: f64| (v * scale).round() as i32;
                self.fs.rects.insert(id.clone(), [px(b.x0), px(b.y0), px(b.x1), px(b.y1)]);
            }
        }
        winrect(&mut self.fs, g);
        // the layers open in this window and their items (a select's options),
        // where they are in its pixels; the windows gone, theirs with them
        let mut ls = Vec::new();
        for (n, (lid, kind)) in g.layers.iter().enumerate() {
            let Some(w) = g.root.get_widget(*lid) else { continue };
            let px = |v: f64| (v * scale).round() as i32;
            let b = w.ctx().bounding_box();
            ls.push(format!("{n} {kind} {} {} {} {}", px(b.x0), px(b.y0), px(b.x1), px(b.y1)));
            for (i, c) in w.children().iter().enumerate() {
                let b = c.ctx().bounding_box();
                ls.push(format!("{n} item {i} {} {} {} {}", px(b.x0), px(b.y0), px(b.x1), px(b.y1)));
            }
        }
        self.fs.layers.insert(node.clone(), ls);
        self.canvas_shown(gi);
        let sc = &self.fs.scene;
        self.fs.layers.retain(|w, _| w == ROOT || sc.nodes.get(w).is_some_and(|n| n.kind == Kind::Window));
        if moving {
            self.another();
        }
    }

    /// another frame for what moves: not before FRAME after the last one
    /// (about_to_wait waits for it)
    fn another(&mut self) {
        let at = self.lastframe.map_or_else(std::time::Instant::now, |t| t + FRAME);
        self.due = Some(self.due.map_or(at, |d| d.min(at)));
    }
}

impl ApplicationHandler<UserEvent> for App {
    fn resumed(&mut self, el: &ActiveEventLoop) {
        if !self.guis.is_empty() {
            return;
        }
        let Some(g) = self.make_gui(el, ROOT) else {
            el.exit();
            return;
        };
        self.guis.push(g);
        // the window nodes there already
        self.windows(el);
        self.textstyles(&HashMap::new());
        println!("{}", self.srv);
    }

    /// a frame due (another): asked for when its time came, else waited for
    fn about_to_wait(&mut self, el: &ActiveEventLoop) {
        // the keyboard's focus moved (a click, Tab, focus 1, its node gone):
        // blur the node that had it, focus the one that has it
        for gi in 0..self.guis.len() {
            let f = focusnode(&self.fs.scene, &self.ids, &self.guis[gi]);
            if f != self.guis[gi].focused {
                let old = std::mem::replace(&mut self.guis[gi].focused, f.clone());
                if let Some(o) = old.filter(|o| self.fs.scene.nodes.contains_key(o)) {
                    self.event(format!("blur {o}"));
                }
                if let Some(n) = f {
                    self.event(format!("focus {n}"));
                }
            }
        }
        let now = std::time::Instant::now();
        // a tooltip waited for long enough
        if let Some((gw, id, _)) = self.tipdue.clone().filter(|d| now >= d.2) {
            self.tipdue = None;
            self.showtip(&gw, &id);
        }
        if self.due.is_some_and(|t| now >= t) {
            self.due = None;
            for g in &self.guis {
                g.window.request_redraw();
            }
        }
        // woken for the next frame or tooltip
        match self.due.into_iter().chain(self.tipdue.as_ref().map(|d| d.2)).min() {
            Some(t) => el.set_control_flow(ControlFlow::WaitUntil(t)),
            None => el.set_control_flow(ControlFlow::Wait),
        }
    }

    fn user_event(&mut self, el: &ActiveEventLoop, ev: UserEvent) {
        match ev {
            UserEvent::NineP(m) => {
                let r = self.fs.handle(&m);
                self.send(r);
                self.apply_changes(el);
                self.canvases();
                self.signals(el);
            }
            UserEvent::Hangup => {}
            UserEvent::ClientGone => el.exit(),
            // as the close button: the clients hear close, then ui ends
            UserEvent::WindowGone => {
                self.event("close".to_string());
                el.exit();
            }
            UserEvent::Fonts => {
                for g in &mut self.guis {
                    registerlater(&mut self.laterfonts, g);
                }
            }
            UserEvent::GpuRetry => {
                for g in &self.guis {
                    if g.gpuretry.is_some() {
                        g.window.request_redraw();
                    }
                }
            }
        }
    }

    fn window_event(&mut self, el: &ActiveEventLoop, id: WindowId, event: WinitWindowEvent) {
        if self.debug && !matches!(event, WinitWindowEvent::RedrawRequested) {
            eprintln!("ui: {id:?} {event:?}");
        }
        let Some(gi) = self.guis.iter().position(|g| g.window.id() == id) else { return };
        let main = gi == 0;
        let g = &mut self.guis[gi];
        // a press or a key: the tooltip goes, none waits
        if matches!(event, WinitWindowEvent::MouseInput { state: winit::event::ElementState::Pressed, .. } | WinitWindowEvent::KeyboardInput { .. }) {
            untip(g);
            self.tipdue = None;
        }
        if let WinitWindowEvent::ModifiersChanged(m) = &event {
            self.mods = m.state();
        }
        // a menu or a select's list open takes the pointer, not the canvas under it
        let popup = !g.menus.is_empty() || g.layers.iter().any(|l| l.1 != "tooltip");
        if self.canvas_wheel(gi, &event, popup) {
            return;
        }
        let g = &mut self.guis[gi];
        // the wheel's steps (lines) given to the widgets a part each frame (redraw)
        if let WinitWindowEvent::MouseWheel { delta: winit::event::MouseScrollDelta::LineDelta(x, y), .. } = event {
            // a line in physical pixels at the window system's scale (Masonry's
            // portal takes pixels as physical)
            let line = WHEELLINE * g.root.scale_factor();
            g.wheel.0 += x as f64 * line;
            g.wheel.1 += y as f64 * line;
            self.another();
            self.signals(el);
            return;
        }
        if let Some(t) = g.reducer.reduce(g.root.scale_factor(), &event) {
            match t {
                WindowEventTranslation::Keyboard(k) => {
                    if self.debug {
                        eprintln!("ui: key {k:?}");
                    }
                    // Enter and Escape held act once in a menu and a list
                    let again = k.repeat && matches!(k.key, Key::Named(NamedKey::Enter | NamedKey::Escape));
                    // a menu open takes the keys (the deepest one)
                    if let Some(lid) = g.menus.last().map(|o| o.layer) {
                        if let Some(c) = (k.state == KeyState::Down && !again).then(|| chord(&k)).flatten() {
                            g.root.edit_widget(lid, |mut w| {
                                menu::Menu::key(&mut w.downcast::<menu::Menu>(), &c);
                            });
                        }
                        self.signals(el);
                        return;
                    }
                    // ^V (and shift-Insert): the snarf buffer into the text box
                    // with the focus, as text pasted; Masonry's text boxes copy
                    // and cut by ^C, ^X into it themselves (ClipboardStore)
                    // a key a node takes (its keys): an event, not the widget's
                    let hit = (k.state == KeyState::Down)
                        .then(|| chord(&k))
                        .flatten()
                        .and_then(|c| {
                            let f = g.root.focused_widget().and_then(|f| self.ids.node.get(&f)).map(|s| s.as_str());
                            keyed(&self.fs.scene, f, &g.node, &c).map(|id| (id, c))
                        });
                    if let Some((id, c)) = hit {
                        for m in self.fs.event(format!("key {id} {c}")) {
                            if self.out.write1(&m).is_err() {
                                break;
                            }
                        }
                        return;
                    }
                    // a canvas with input 1 and the focus: every key its client's
                    // (Tab too, which would move the focus)
                    if let Some(id) = g
                        .root
                        .focused_widget()
                        .and_then(|f| self.ids.node.get(&f))
                        .filter(|id| rawinput(&self.fs.scene, id))
                        .cloned()
                    {
                        if k.state == KeyState::Down {
                            if let Some(l) = rawkey(&k, self.mods) {
                                self.event(format!("input {id} {l}"));
                            }
                        }
                        return;
                    }
                    // the selectable list pressed in last, the focus in it or
                    // nowhere: up, down, home, end, pgup, pgdown move its pick,
                    // Enter tells it (enter list child)
                    let sc = &self.fs.scene;
                    if g.picklist.as_ref().is_some_and(|l| sc.nodes.get(l).is_none_or(|n| n.kind != Kind::List || n.prop("selectable") != Some("1"))) {
                        g.picklist = None;
                    }
                    let f = g.root.focused_widget().and_then(|f| self.ids.node.get(&f));
                    let listkey = g
                        .picklist
                        .clone()
                        .filter(|l| f.is_none_or(|f| within(sc, f, l)))
                        .and_then(|l| (k.state == KeyState::Down).then(|| chord(&k)).flatten().map(|c| (l, c)));
                    if let Some((l, c)) = listkey {
                        let n = laid(sc, &l).len();
                        let cur = sc.nodes[&l].num("selected").filter(|i| *i >= 0.0 && (*i as usize) < n).map(|i| i as usize);
                        // a page: as many children as the list shows
                        let page = self.ids.active.get(&l).map_or(1, |a| a.len().saturating_sub(1).max(1));
                        let to = match (c.as_str(), cur) {
                            (_, _) if n == 0 => None,
                            ("down", None) | ("home", _) => Some(0),
                            ("up", None) | ("end", _) => Some(n - 1),
                            ("down", Some(i)) => Some((i + 1).min(n - 1)),
                            ("up", Some(i)) => Some(i.saturating_sub(1)),
                            ("pgdown", i) => Some(i.map_or(0, |i| (i + page).min(n - 1))),
                            ("pgup", i) => Some(i.map_or(0, |i| i.saturating_sub(page))),
                            ("enter", Some(i)) => {
                                if !again {
                                    let ch = laid(sc, &l)[i].clone();
                                    self.event(format!("enter {l} {ch}"));
                                }
                                return;
                            }
                            _ => None,
                        };
                        if let Some(i) = to {
                            self.pick(&l, i);
                            self.signals(el);
                            return;
                        }
                        if matches!(c.as_str(), "down" | "up" | "home" | "end" | "pgdown" | "pgup") {
                            return;
                        }
                    }
                    let paste = k.state == KeyState::Down
                        && match &k.key {
                            Key::Character(c) => k.modifiers.ctrl() && c.eq_ignore_ascii_case("v"),
                            Key::Named(NamedKey::Insert) => k.modifiers.shift(),
                            _ => false,
                        };
                    let h = match paste.then(p9win::snarf) {
                        Some(Ok(t)) if !t.is_empty() => g.root.handle_text_event(TextEvent::ClipboardPaste(t)),
                        Some(_) => masonry::core::Handled::Yes,
                        None => g.root.handle_text_event(TextEvent::Keyboard(k)),
                    };
                    if self.debug {
                        eprintln!("ui: key handled {h:?}");
                    }
                }
                WindowEventTranslation::Pointer(p) => {
                    if self.debug {
                        eprintln!("ui: pointer {p:?}");
                    }
                    let h = g.root.handle_pointer_event(p);
                    if self.debug {
                        eprintln!("ui: pointer handled {h:?}");
                    }
                }
            }
        }
        // a press on a node that asks for the mouse (mouse 1): mouse id b n x
        // y, as well as to its widget; button 3 then not plumbed
        let mut claimed = false;
        let mut opens = None;
        let mut picks = None;
        if let WinitWindowEvent::MouseInput { state: winit::event::ElementState::Pressed, button, .. } = &event {
            let b = match button {
                winit::event::MouseButton::Left => 1,
                winit::event::MouseButton::Middle => 2,
                winit::event::MouseButton::Right => 3,
                _ => 0,
            };
            // a press outside the menus open closes them; button 3 on a node
            // with a menu opens it there, not plumbed
            let sf = g.root.scale_factor();
            let p = masonry::kurbo::Point::new(g.pointer.0 / sf, g.pointer.1 / sf);
            let inmenu = g.menus.iter().any(|o| g.root.get_widget(o.layer).is_some_and(|w| w.ctx().bounding_box().contains(p)));
            if !inmenu {
                while let Some(o) = g.menus.pop() {
                    g.layers.retain(|l| l.0 != o.layer);
                    g.root.remove_layer(o.layer);
                    g.window.request_redraw();
                }
                if b == 3 {
                    opens = menuat(&self.fs, &g.node, g.pointer).map(|(m, by)| (m, by, p));
                    claimed = opens.is_some();
                }
            }
            if let Some((id, x, y)) = (b > 0).then(|| pointed(&self.fs, &g.node, g.pointer)).flatten() {
                let now = std::time::Instant::now();
                let n = match &self.lastpress {
                    Some((lid, lb, t, (lx, ly)))
                        if *lid == id && *lb == b && now.duration_since(*t) < DOUBLE && (lx - g.pointer.0).abs() < 4.0 && (ly - g.pointer.1).abs() < 4.0 =>
                    {
                        2
                    }
                    _ => 1,
                };
                // a third press is a first again
                self.lastpress = (n == 1).then(|| (id.clone(), b, now, g.pointer));
                // mouse 2: its moves while the button is held, and the release
                if g.held.is_none() && self.fs.scene.nodes.get(&id).and_then(|n| n.prop("mouse")) == Some("2") {
                    g.held = Some((id.clone(), b, (g.pointer.0 - x as f64, g.pointer.1 - y as f64)));
                }
                for m in self.fs.event(format!("mouse {id} {b} {n} {x} {y}")) {
                    if self.out.write1(&m).is_err() {
                        break;
                    }
                }
                claimed |= b == 3;
            }
            // button 1 in a selectable list: the child under the pointer picked;
            // the list takes the arrow keys until a press elsewhere
            if b == 1 && !inmenu {
                let (px, py) = (g.pointer.0.floor() as i32, g.pointer.1.floor() as i32);
                let fs = &self.fs;
                let l = under(fs, &g.node, g.pointer, |n| n.kind == Kind::List && n.prop("selectable") == Some("1")).map(|h| h.0);
                picks = l.as_ref().and_then(|l| {
                    laid(&fs.scene, l)
                        .iter()
                        .position(|c| fs.rects.get(c).is_some_and(|r| px >= r[0] && px < r[2] && py >= r[1] && py < r[3]))
                        .map(|i| (l.clone(), i))
                });
                g.picklist = l;
            }
        }
        // a node with mouse 2 the button was pressed on: the pointer's moves
        // (drag id b x y) and the button's release (release id b x y), in its
        // pixels as it was at the press (outside it too); the window's focus
        // lost, a release where the pointer was
        let mut lines = Vec::new();
        if g.held.as_ref().is_some_and(|h| !self.fs.scene.nodes.contains_key(&h.0)) {
            g.held = None; // the node deleted meanwhile
        }
        if let Some((id, b, o)) = g.held.clone() {
            let at = |p: (f64, f64)| ((p.0 - o.0).floor() as i32, (p.1 - o.1).floor() as i32);
            match &event {
                WinitWindowEvent::CursorMoved { position, .. } => {
                    let (x, y) = at((position.x, position.y));
                    lines.push(format!("drag {id} {b} {x} {y}"));
                }
                WinitWindowEvent::MouseInput { state: winit::event::ElementState::Released, button, .. }
                    if b == match button {
                        winit::event::MouseButton::Left => 1,
                        winit::event::MouseButton::Middle => 2,
                        winit::event::MouseButton::Right => 3,
                        _ => 0,
                    } =>
                {
                    let (x, y) = at(g.pointer);
                    lines.push(format!("release {id} {b} {x} {y}"));
                    g.held = None;
                    recursor(&self.fs, g);
                }
                WinitWindowEvent::Focused(false) => {
                    let (x, y) = at(g.pointer);
                    lines.push(format!("release {id} {b} {x} {y}"));
                    g.held = None;
                }
                _ => {}
            }
        }
        for l in lines {
            for m in self.fs.event(l) {
                if self.out.write1(&m).is_err() {
                    break;
                }
            }
        }
        let gw = g.node.clone();
        self.canvas_pointer(gi, &event, popup);
        if let Some((m, by, p)) = opens {
            self.openmenu(&gw, &m, Some(&by), p, 0, false, true);
        }
        if let Some((l, i)) = picks {
            self.pick(&l, i);
        }
        let g = &mut self.guis[gi];
        match event {
            WinitWindowEvent::ScaleFactorChanged { scale_factor, .. } => {
                g.root.handle_window_event(WindowEvent::Rescale(scale_factor));
                g.window.request_redraw();
            }
            WinitWindowEvent::Resized(s) => {
                g.root.handle_window_event(WindowEvent::Resize(PhysicalSize::new(s.width, s.height)));
                if main {
                    self.fs.size = (s.width, s.height);
                }
                g.window.request_redraw();
            }
            WinitWindowEvent::Moved(p) => {
                if main {
                    self.fs.origin = (p.x, p.y);
                }
                winrect(&mut self.fs, g);
            }
            WinitWindowEvent::CursorMoved { position, .. } => {
                g.pointer = (position.x, position.y);
                recursor(&self.fs, g);
                // a tooltip goes when the pointer moves off where it showed;
                // resting on a node with one shows it after TIPWAIT
                if let Some((_, at)) = g.tip {
                    if (at.0 - g.pointer.0).abs() > 3.0 || (at.1 - g.pointer.1).abs() > 3.0 {
                        untip(g);
                    }
                }
                let on = under(&self.fs, &g.node, g.pointer, |n| n.prop("tooltip").is_some_and(|t| !t.is_empty())).map(|(i, _, _)| i);
                self.tipdue = match on {
                    Some(id) if g.tip.is_none() && g.menus.is_empty() => Some((g.node.clone(), id, std::time::Instant::now() + TIPWAIT)),
                    _ => self.tipdue.take().filter(|d| d.0 != g.node),
                };
            }
            WinitWindowEvent::CursorLeft { .. } => {
                untip(g);
                self.tipdue = self.tipdue.take().filter(|d| d.0 != g.node);
            }
            // a click of button 3 on text plumbs it, as acme: Masonry tells neither a
            // word nor a selection, so the label's or text box's text, all of it
            WinitWindowEvent::MouseInput { state, button: winit::event::MouseButton::Right, .. } => {
                if state.is_pressed() {
                    g.b3at = (!claimed).then_some(g.pointer);
                } else if let Some(at) = g.b3at.take() {
                    if (at.0 - g.pointer.0).abs() < 3.0 && (at.1 - g.pointer.1).abs() < 3.0 {
                        // the pointer's physical pixels, Masonry's logical
                        let sc = g.root.scale_factor();
                        let text = textat(&g.root, (at.0 / sc, at.1 / sc));
                        if let Some(t) = text {
                            plumb(&t);
                        }
                    }
                }
            }
            // the desktop's theme changed (/dev/theme, written): its colours now
            WinitWindowEvent::ThemeChanged(_) => {
                let palette = look::Palette::from_theme(&desk::theme::current());
                g.root.set_default_properties(Arc::new(look::property_set(&palette)));
                g.background = palette.background;
                // the picked children's backgrounds: the new menuhigh
                self.ids.pick = Some(palette.high);
                let sc = &self.fs.scene;
                for (l, n) in &sc.nodes {
                    if n.kind == Kind::List && n.prop("selectable") == Some("1") && owner(sc, l) == g.node {
                        restylekids(g, sc, &self.ids, l);
                    }
                }
                g.window.request_redraw();
            }
            WinitWindowEvent::Focused(f) => {
                g.root.handle_text_event(TextEvent::WindowFocusChange(f));
            }
            // hidden (wsys' Hide, wctl hide): nothing drawn, animations wait; shown
            // again: what changed meanwhile is drawn, the animations go on
            WinitWindowEvent::Occluded(o) => {
                g.hidden = o;
                if !o {
                    g.window.request_redraw();
                }
            }
            WinitWindowEvent::RedrawRequested => self.redraw(gi),
            // the root's window: ui ends; a window node's: its client is told
            // (close id) and deletes the node, or keeps it (a dialog that asks)
            WinitWindowEvent::CloseRequested if main => {
                self.event("close".to_string());
                el.exit();
            }
            WinitWindowEvent::CloseRequested => {
                let n = g.node.clone();
                self.event(format!("close {n}"));
            }
            _ => {}
        }
        self.signals(el);
    }
}

/// a client's messages as they come over the connection, whole: a read need
/// not be one (a message of msize, 64 KiB and its header, is more than a
/// pipe keeps whole: ninep::Frames)
fn reader(fd: Fd, proxy: EventLoopProxy<UserEvent>) {
    let mut b = vec![0u8; 65536 + ninep::IOHDRSZ as usize];
    let mut frames = ninep::Frames::new(b.len());
    'conn: loop {
        match fd.read(&mut b) {
            Ok(n) if n > 0 => match frames.push(&b[..n]) {
                Ok(ms) => {
                    for m in ms {
                        if proxy.send_event(UserEvent::NineP(m)).is_err() {
                            break 'conn;
                        }
                    }
                }
                Err(e) => {
                    eprintln!("ui: {e}");
                    break;
                }
            },
            _ => break,
        }
    }
    let _ = proxy.send_event(UserEvent::Hangup);
}

/// $UIDEBUG: what wgpu, Masonry, ... log, on stderr
struct Logger;

impl log::Log for Logger {
    fn enabled(&self, _: &log::Metadata<'_>) -> bool {
        true
    }
    fn log(&self, r: &log::Record<'_>) {
        eprintln!("ui: {} {}: {}", r.level(), r.target(), r.args());
    }
    fn flush(&self) {}
}

fn main() {
    mark("main");
    if std::env::var_os("UIDEBUG").is_some() {
        log::set_logger(&Logger).ok();
        log::set_max_level(log::LevelFilter::Debug);
    }
    let args: Vec<String> = std::env::args().collect();
    let user = std::fs::read_to_string("/dev/user").unwrap_or_else(|_| "none".into());
    let mut srv = format!("ui.{}.{}", user.trim(), std::process::id());
    let mut cpu = false;
    let mut life = None;
    let mut i = 1;
    while i < args.len() {
        match args[i].as_str() {
            "-p" => cpu = true,
            "-c" if i + 1 < args.len() => {
                life = Some(args[i + 1].clone());
                i += 1;
            }
            "-s" if i + 1 < args.len() => {
                srv = args[i + 1].clone();
                i += 1;
            }
            _ => {
                eprintln!("usage: ui [-c lifeline] [-p] [-s srvname]");
                std::process::exit(1);
            }
        }
        i += 1;
    }
    let (ours, theirs) = match p9win::sys::pipe() {
        Ok(p) => p,
        Err(e) => {
            eprintln!("ui: pipe: {e}");
            std::process::exit(1);
        }
    };
    // held open: /srv/srv goes with ui (ORCLOSE), also when a note ends it
    let _posted = match p9win::sys::post(&srv, &theirs) {
        Ok(f) => f,
        Err(e) => {
            eprintln!("ui: /srv/{srv}: {e}");
            std::process::exit(1);
        }
    };
    drop(theirs);
    let el = match EventLoop::<UserEvent>::with_user_event().build() {
        Ok(el) => el,
        Err(e) => {
            eprintln!("ui: {e}");
            std::process::exit(1);
        }
    };
    let input = Fd::open(&format!("#d/{}", ours.0), OREAD).expect("ui: our end");
    let proxy = el.create_proxy();
    // -c: the program that started ui keeps the other end of the pipe in
    // /srv/lifeline open; it reads end of file when the program ends, however
    // it ends, and ui with it (gone already: ui goes at once)
    if let Some(l) = life {
        let Ok(fd) = Fd::open(&format!("/srv/{l}"), OREAD) else {
            eprintln!("ui: /srv/{l}: its program is gone");
            std::process::exit(0);
        };
        let p = proxy.clone();
        std::thread::spawn(move || {
            let mut b = [0u8; 64];
            while matches!(fd.read(&mut b), Ok(n) if n > 0) {}
            let _ = p.send_event(UserEvent::ClientGone);
        });
    }
    // hangup, which wsys posts when it deletes ui's window (or ends), would
    // end ui at once: caught, the clients read close first
    match std::os::plan9::note::catch("hangup") {
        Ok(n) => {
            let p = proxy.clone();
            std::thread::spawn(move || {
                n.wait();
                let _ = p.send_event(UserEvent::WindowGone);
            });
        }
        Err(e) => eprintln!("ui: hangup: {e}"),
    }
    let fontproxy = proxy.clone();
    std::thread::spawn(move || reader(input, proxy));
    let (signal_tx, signals) = mpsc::channel();
    let mut app = App {
        canvas: HashMap::new(),
        mods: Default::default(),
        anims: HashMap::new(),
        shownv: HashMap::new(),
        fs: Fs::new(user.trim()),
        out: Arc::new(ours),
        guis: Vec::new(),
        ids: Ids::default(),
        signals,
        signal_tx,
        srv: srv.clone(),
        cpu,
        debug: std::env::var_os("UIDEBUG").is_some(),
        lastframe: None,
        due: None,
        tipdue: None,
        reveals: Vec::new(),
        proxy: fontproxy,
        device: None,
        lastpress: None,
        lastdown: None,
        #[cfg(feature = "gpu")]
        early: (!cpu && gpu::present()).then(|| std::thread::spawn(gpu::early)),
        fonts: None,
        laterfonts: None,
    };
    let r = el.run_app(&mut app);
    if let Err(e) = r {
        eprintln!("ui: {e}");
        std::process::exit(1);
    }
}

// SPDX-License-Identifier: MIT
//
// Canvas nodes (ui(4)): what a client draws itself, for programs with a
// layout of their own. A canvas keeps what was written to nodes/id/draw as a
// list of patches, each a transaction of lines:
//
//	begin x y w h		this rectangle anew: older patches inside it go
//	add x y w h		drawn over what is there (what shows through stays)
//	save  restore
//	concat a b c d tx ty	x' = a x + c y + tx, y' = b x + d y + ty
//	clip x y w h
//	fill colour path	path: m x y  l x y  c x1 y1 x2 y2 x y  z  r x y w h
//	gradient colour colour path	from the top of the path's bounds to the bottom
//	stroke colour width [dash n,n,...] path
//	text x y colour size weight italic 'families' 'text'	(y: the baseline)
//	image node x y w h	an image or svg node's picture
//	picture node x y w h	another canvas' patches
//	end
//
// in logical pixels, clipped to the patch's rectangle. The text is laid out
// once, when it is written, by the Typesetter that also answers measure
// (ui(4)), so that what is measured is what is drawn.

use std::collections::{BTreeMap, HashMap};
use std::rc::Rc;
use std::sync::Arc;

use masonry::accesskit::{Node, Role};
use masonry::core::{
    AccessCtx, BrushIndex, ChildrenIds, EventCtx, LayoutCtx, MeasureCtx, PaintCtx, PointerEvent, PropertiesMut, PropertiesRef,
    RegisterCtx, Widget, WidgetMut, render_text,
};
use masonry::imaging::{Painter, record::Scene as Picture};
use masonry::kurbo::{Affine, Axis, BezPath, Rect, Shape, Size, Stroke};
use masonry::layout::{LenReq, Length};
use masonry::parley::fontique::GenericFamily;
use masonry::parley::style::{FontFamily, FontStyle, FontWeight};
use masonry::parley::{FontContext, Layout, LayoutContext, StyleProperty};
use masonry::peniko::{Blob, Brush, Color, Gradient, ImageAlphaType, ImageBrush, ImageData, ImageFormat};

use crate::scene::{Kind, Scene, unquote};

/// the most operations a canvas keeps (a client that ignores redraw)
const MAXOPS: usize = 200_000;
/// a canvas in a canvas in a canvas ...: no deeper
const MAXDEPTH: usize = 8;

enum Op {
    Save,
    Restore,
    Concat(Affine),
    Clip(Rect),
    Fill(BezPath, Brush),
    Stroke(BezPath, Stroke, Brush),
    Text(f64, f64, Brush, Rc<Line>),
    Image(String, Rect),
    Canvas(String, Rect),
}

struct Patch {
    rect: Rect,
    ops: Vec<Op>,
    done: Option<Picture>, // recorded; not kept if it shows other nodes
}

#[derive(Default)]
struct Canvas {
    patches: Vec<Patch>,
    base: usize,  // the operations after the last patch that replaced all others
    asked: bool,  // redraw told, no such patch since
}

impl Canvas {
    fn ops(&self) -> usize {
        self.patches.iter().map(|p| p.ops.len() + 1).sum()
    }
    fn shows(&self, id: &str) -> bool {
        self.patches.iter().any(|p| p.ops.iter().any(|o| matches!(o, Op::Image(n, _) | Op::Canvas(n, _) if n == id)))
    }
}

#[derive(Default)]
pub struct Canvases {
    map: HashMap<String, Canvas>,
    type_: Option<Typesetter>,
    images: HashMap<String, (Arc<crate::image::Picture>, ImageBrush)>, // a brush per picture: the GPU keeps it by its Blob
    svgs: HashMap<String, (Arc<resvg::usvg::Tree>, (u32, u32), ImageBrush)>, // drawn, at the size last shown
    pub dirty: BTreeMap<String, Option<Rect>>, // what changed since it was shown (None: all)
    pub asks: Vec<String>,                     // canvases to be drawn anew (redraw id)
}

impl Canvases {
    /// a write of nodes/id/draw, whole: all its patches or none
    pub fn write(&mut self, id: &str, text: &str) -> Result<(), String> {
        let mut new: Vec<(bool, Patch)> = Vec::new();
        let mut open: Option<(bool, Patch, usize)> = None;
        for (i, line) in text.lines().enumerate() {
            let at = |e: String| format!("line {}: {e}", i + 1);
            let (verb, rest) = word(line);
            match (verb, open.as_mut()) {
                ("", _) => {}
                ("begin" | "add", None) => {
                    let rect = rect(rest).map_err(at)?;
                    open = Some((verb == "begin", Patch { rect, ops: Vec::new(), done: None }, 0));
                }
                ("end", Some((_, _, 0))) => {
                    let (fresh, p, _) = open.take().unwrap();
                    new.push((fresh, p));
                }
                ("end", Some(_)) => return Err(at("save without restore".into())),
                (_, None) => return Err(at("begin x y w h, or add, first".into())),
                (_, Some((_, p, depth))) => {
                    let op = self.op(verb, rest).map_err(at)?;
                    match op {
                        Op::Save => *depth += 1,
                        Op::Restore if *depth == 0 => return Err(at("restore without save".into())),
                        Op::Restore => *depth -= 1,
                        _ => {}
                    }
                    p.ops.push(op);
                }
            }
        }
        if open.is_some() {
            return Err("no end".into());
        }
        let c = self.map.entry(id.to_string()).or_default();
        let add: usize = new.iter().map(|p| p.1.ops.len() + 1).sum();
        if new.first().is_none_or(|p| !p.0) && c.ops() + add > MAXOPS {
            return Err("canvas: too many operations: draw it anew".into());
        }
        let mut damage: Option<Rect> = None;
        for (fresh, p) in new {
            damage = Some(damage.map_or(p.rect, |d| d.union(p.rect)));
            if fresh {
                c.patches.retain(|o| !inside(o.rect, p.rect));
            }
            let first = c.patches.is_empty();
            c.patches.push(p);
            if first {
                c.base = c.ops();
                c.asked = false;
            }
        }
        if !c.asked && c.ops() > 2 * c.base + 1000 {
            c.asked = true;
            self.asks.push(id.to_string());
        }
        if let Some(d) = damage {
            self.damage(id, Some(d));
            self.changed(id);
        }
        Ok(())
    }

    fn damage(&mut self, id: &str, r: Option<Rect>) {
        let d = match (self.dirty.get(id), r) {
            (Some(None), _) | (_, None) => None,
            (Some(Some(a)), Some(b)) => Some(a.union(b)),
            (None, Some(b)) => Some(b),
        };
        self.dirty.insert(id.to_string(), d);
    }

    /// node id (an image, a canvas) looks different: the canvases that show it
    pub fn changed(&mut self, id: &str) {
        let mut todo = vec![id.to_string()];
        let mut seen = todo.clone();
        while let Some(n) = todo.pop() {
            let by: Vec<String> = self.map.iter().filter(|(k, c)| !seen.contains(k) && c.shows(&n)).map(|(k, _)| k.clone()).collect();
            for k in by {
                self.damage(&k, None);
                seen.push(k.clone());
                todo.push(k);
            }
        }
    }

    /// a canvas' node made anew (also under an old id): nothing drawn yet
    pub fn forget(&mut self, id: &str) {
        self.map.remove(id);
        self.dirty.remove(id);
        self.images.remove(id);
        self.svgs.remove(id);
    }

    pub fn retain(&mut self, sc: &Scene) {
        self.map.retain(|id, _| sc.nodes.contains_key(id));
        self.dirty.retain(|id, _| sc.nodes.contains_key(id));
        self.images.retain(|id, _| sc.nodes.contains_key(id));
        self.svgs.retain(|id, _| sc.nodes.contains_key(id));
    }

    /// what nodes/id/draw reads: how many patches and operations it keeps
    pub fn stat(&self, id: &str) -> String {
        let c = self.map.get(id);
        format!("{} {}\n", c.map_or(0, |c| c.patches.len()), c.map_or(0, |c| c.ops()))
    }

    fn typesetter(&mut self) -> &mut Typesetter {
        self.type_.get_or_insert_with(Typesetter::new)
    }

    /// measure's lines (size weight italic 'families' 'text'): a line width
    /// ascent descent for each
    pub fn measure(&mut self, text: &str) -> Result<String, String> {
        let mut out = String::new();
        for (i, l) in text.lines().enumerate() {
            let (f, rest) = font(l).map_err(|e| format!("line {}: {e}", i + 1))?;
            let t = self.typesetter();
            let w = t.line(&f, &unquoted(rest)).width;
            let (a, d) = t.height(&f);
            out += &format!("{} {} {}\n", num(w), num(a), num(d));
        }
        Ok(out)
    }

    fn op(&mut self, verb: &str, rest: &str) -> Result<Op, String> {
        Ok(match verb {
            "save" => Op::Save,
            "restore" => Op::Restore,
            "concat" => Op::Concat(Affine::new(nums::<6>(rest)?.0)),
            "clip" => Op::Clip(rect(rest)?),
            "fill" => {
                let (c, p) = colour(rest)?;
                Op::Fill(path(p)?, c.into())
            }
            "gradient" => {
                let (c0, p) = colour(rest)?;
                let (c1, p) = colour(p)?;
                let p = path(p)?;
                let b = p.bounding_box();
                Op::Fill(p, Gradient::new_linear((b.x0, b.y0), (b.x0, b.y1)).with_stops([c0, c1]).into())
            }
            "stroke" => {
                let (c, r) = colour(rest)?;
                let ([w], mut r) = nums::<1>(r)?;
                let mut s = Stroke::new(w.max(0.0));
                if let ("dash", d) = word(r) {
                    let (l, p) = word(d);
                    let v = l.split(',').map(number).collect::<Result<Vec<f64>, _>>()?;
                    if v.iter().any(|x| *x < 0.0) || v.iter().sum::<f64>() < 0.01 {
                        return Err(format!("bad dashes {l}"));
                    }
                    s = s.with_dashes(0.0, v);
                    r = p;
                }
                Op::Stroke(path(r)?, s, c.into())
            }
            "text" => {
                let ([x, y], r) = nums::<2>(rest)?;
                let (c, r) = colour(r)?;
                let (f, t) = font(r)?;
                Op::Text(x, y, c.into(), self.typesetter().line(&f, &unquoted(t)))
            }
            "image" | "picture" => {
                let (id, r) = word(rest);
                if id.is_empty() {
                    return Err(format!("usage: {verb} node x y w h"));
                }
                let r = rect(r)?;
                if verb == "image" { Op::Image(id.into(), r) } else { Op::Canvas(id.into(), r) }
            }
            _ => return Err(format!("unknown operation {verb}")),
        })
    }

    /// what canvas id shows, for its widget
    pub fn picture(&mut self, id: &str, sc: &Scene) -> Picture {
        let mut out = Picture::new();
        self.draw(id, sc, &mut out, Affine::IDENTITY, 0);
        out
    }

    fn draw(&mut self, id: &str, sc: &Scene, out: &mut Picture, at: Affine, depth: usize) {
        // (taken out meanwhile: a canvas in itself shows nothing there)
        let Some(mut c) = self.map.remove(id) else { return };
        for p in &mut c.patches {
            if let Some(d) = &p.done {
                out.append_transformed(d, at);
                continue;
            }
            let mut rec = Picture::new();
            let own = self.patch(p, sc, &mut rec, depth);
            out.append_transformed(&rec, at);
            if own {
                p.done = Some(rec);
            }
        }
        self.map.insert(id.to_string(), c);
    }

    /// an svg node's picture, drawn twice as big as it shows (sharp at the
    /// window's scale 2) and kept
    fn svg(&mut self, id: &str, t: &Arc<resvg::usvg::Tree>, r: Rect, at: Affine, out: &mut Picture) {
        let c = at.as_coeffs();
        let px = |l: f64, a: f64, b: f64| (2.0 * l * a.hypot(b)).ceil().clamp(1.0, 4096.0) as u32;
        let (w, h) = (px(r.width(), c[0], c[1]), px(r.height(), c[2], c[3]));
        if self.svgs.get(id).is_none_or(|(o, s, _)| !Arc::ptr_eq(o, t) || *s != (w, h)) {
            let Some(mut p) = resvg::tiny_skia::Pixmap::new(w, h) else { return };
            let k = resvg::tiny_skia::Transform::from_scale(w as f32 / t.size().width(), h as f32 / t.size().height());
            resvg::render(t, k, &mut p.as_mut());
            let b = ImageBrush::new(ImageData {
                data: p.take().into(),
                format: ImageFormat::Rgba8,
                alpha_type: ImageAlphaType::AlphaPremultiplied,
                width: w,
                height: h,
            });
            self.svgs.insert(id.to_string(), (t.clone(), (w, h), b));
        }
        let k = Affine::new([r.width() / w as f64, 0.0, 0.0, r.height() / h as f64, r.x0, r.y0]);
        Painter::new(out).draw_image(&self.svgs[id].2, at * k);
    }

    /// a patch recorded; whether it shows no other node
    fn patch(&mut self, p: &Patch, sc: &Scene, out: &mut Picture, depth: usize) -> bool {
        let mut own = true;
        let mut at = Affine::IDENTITY;
        let mut clips = 1;
        let mut saved = Vec::new();
        Painter::new(out).push_fill_clip(p.rect);
        for op in &p.ops {
            match op {
                Op::Save => saved.push((at, clips)),
                Op::Restore => {
                    let (a, n) = saved.pop().unwrap_or((Affine::IDENTITY, 1));
                    at = a;
                    while clips > n {
                        out.pop_clip();
                        clips -= 1;
                    }
                }
                Op::Concat(m) => at *= *m,
                Op::Clip(r) => {
                    Painter::new(out).push_fill_clip_transformed(*r, at);
                    clips += 1;
                }
                Op::Fill(path, b) => Painter::new(out).fill(path, b).transform(at).draw(),
                Op::Stroke(path, s, b) => Painter::new(out).stroke(path, s, b).transform(at).draw(),
                Op::Text(x, y, b, l) => {
                    let t = at * Affine::translate((*x, *y - l.baseline));
                    render_text(&mut Painter::new(out), t, &l.layout, std::slice::from_ref(b), false);
                }
                Op::Image(n, r) => {
                    own = false;
                    if let Some(t) = sc.svgs.get(n) {
                        self.svg(n, t, *r, at, out);
                        continue;
                    }
                    let Some(i) = sc.images.get(n) else { continue };
                    if self.images.get(n).is_none_or(|(p, _)| !Arc::ptr_eq(p, i)) {
                        self.images.insert(n.clone(), (i.clone(), crate::picture(sc, n)));
                    }
                    let (w, h) = (i.width as f64, i.height as f64);
                    if w > 0.0 && h > 0.0 && r.width() > 0.0 && r.height() > 0.0 {
                        let t = at * Affine::new([r.width() / w, 0.0, 0.0, r.height() / h, r.x0, r.y0]);
                        Painter::new(out).draw_image(&self.images[n].1, t);
                    }
                }
                Op::Canvas(n, r) => {
                    own = false;
                    let Some(node) = sc.nodes.get(n).filter(|k| k.kind == Kind::Canvas && depth < MAXDEPTH) else { continue };
                    // its width and height fill the rectangle; without them
                    // as big as it is
                    let k = |p: &str, l: f64| node.num(p).filter(|v| *v > 0.0).map_or(1.0, |v| l / v);
                    let t = Affine::new([k("width", r.width()), 0.0, 0.0, k("height", r.height()), r.x0, r.y0]);
                    Painter::new(out).push_fill_clip_transformed(*r, at);
                    self.draw(n, sc, out, at * t, depth + 1);
                    out.pop_clip();
                }
            }
        }
        for _ in 0..clips {
            out.pop_clip();
        }
        own
    }
}

fn inside(a: Rect, b: Rect) -> bool {
    a.x0 >= b.x0 && a.y0 >= b.y0 && a.x1 <= b.x1 && a.y1 <= b.y1
}

// ---- the lines' words ----

fn word(s: &str) -> (&str, &str) {
    let s = s.trim_start();
    match s.find(char::is_whitespace) {
        Some(i) => (&s[..i], &s[i + 1..]),
        None => (s, ""),
    }
}

fn number(s: &str) -> Result<f64, String> {
    s.parse::<f64>().ok().filter(|x| x.is_finite() && x.abs() < 1e9).ok_or_else(|| format!("bad number {s:?}"))
}

fn nums<const N: usize>(mut s: &str) -> Result<([f64; N], &str), String> {
    let mut v = [0.0; N];
    for x in &mut v {
        let (w, r) = word(s);
        *x = number(w)?;
        s = r;
    }
    Ok((v, s))
}

fn rect(s: &str) -> Result<Rect, String> {
    let ([x, y, w, h], _) = nums::<4>(s)?;
    Ok(Rect::new(x, y, x + w.max(0.0), y + h.max(0.0)))
}

fn colour(s: &str) -> Result<(Color, &str), String> {
    let (w, r) = word(s);
    Ok((crate::colour(w).ok_or_else(|| format!("bad colour {w:?}"))?, r))
}

fn path(mut s: &str) -> Result<BezPath, String> {
    let mut p = BezPath::new();
    loop {
        let (w, r) = word(s);
        s = r;
        match w {
            "" => return Ok(p),
            "m" => {
                let (v, r) = nums::<2>(s)?;
                p.move_to((v[0], v[1]));
                s = r;
            }
            "r" => {
                let r4 = rect(s)?;
                s = nums::<4>(s)?.1;
                p.extend(r4.path_elements(0.1));
            }
            _ if p.elements().is_empty() => return Err("a path starts with m or r".into()),
            "l" => {
                let (v, r) = nums::<2>(s)?;
                p.line_to((v[0], v[1]));
                s = r;
            }
            "c" => {
                let (v, r) = nums::<6>(s)?;
                p.curve_to((v[0], v[1]), (v[2], v[3]), (v[4], v[5]));
                s = r;
            }
            "z" => p.close_path(),
            _ => return Err(format!("bad path at {w:?}")),
        }
    }
}

/// a word in rc's quotes at the start of s (or one without), as written, and
/// what is after it
fn quoted(s: &str) -> (&str, &str) {
    let s = s.trim_start();
    if !s.starts_with('\'') {
        return word(s);
    }
    let b = s.as_bytes();
    let mut i = 1;
    while i < b.len() {
        if b[i] == b'\'' {
            if b.get(i + 1) != Some(&b'\'') {
                return (&s[..i + 1], &s[i + 1..]);
            }
            i += 1;
        }
        i += 1;
    }
    (s, "")
}

/// the last word of a line: in quotes, or the rest of the line
fn unquoted(s: &str) -> String {
    let s = s.strip_prefix(' ').unwrap_or(s);
    unquote(if s.starts_with('\'') { quoted(s).0 } else { s })
}

/// a number in an event or an answer: hundredths, whole ones without a point
pub fn num(x: f64) -> String {
    let r = (x * 100.0).round() / 100.0;
    format!("{}", if r == 0.0 { 0.0 } else { r })
}

// ---- text ----

#[derive(Clone, PartialEq, Eq, Hash)]
struct Font {
    size: u32, // hundredths of a pixel
    weight: u16,
    italic: bool,
    families: String,
}

/// size weight italic 'families', and what is after them
fn font(s: &str) -> Result<(Font, &str), String> {
    let ([z, w, i], r) = nums::<3>(s)?;
    let (f, r) = quoted(r);
    if !(z > 0.0 && z <= 1000.0) {
        return Err(format!("bad font size {z}"));
    }
    Ok((Font { size: (z * 100.0) as u32, weight: w.clamp(1.0, 1000.0) as u16, italic: i != 0.0, families: unquote(f) }, r))
}

/// a text laid out in one line
struct Line {
    layout: Layout<BrushIndex>,
    baseline: f64,
    width: f64, // with the blanks at its end
}

struct Typesetter {
    fonts: FontContext,
    ctx: LayoutContext<BrushIndex>,
    others: String, // every family, the desktop's first: what a font asked for lacks
    lines: HashMap<Font, HashMap<String, Rc<Line>>>,
    kept: usize,
    heights: HashMap<Font, (f64, f64)>,
}

impl Typesetter {
    /// with all fonts of /lib/font/ttf at once: a width must not change
    /// because a font came later
    fn new() -> Typesetter {
        let mut fonts = FontContext::default();
        let (now, later) = crate::fontfiles(&desk::theme::current().uifont);
        let (mut ids, mut names) = (Vec::new(), Vec::new());
        for p in now.iter().chain(&later) {
            let Ok(b) = std::fs::read(p) else { continue };
            for (id, _) in fonts.collection.register_fonts(Blob::new(Arc::new(b)), None) {
                if !ids.contains(&id) {
                    ids.push(id);
                    names.push(fonts.collection.family_name(id).unwrap_or("").to_string());
                }
            }
        }
        let mono = |yes: bool| {
            let (ids, names) = (&ids, &names);
            ids.iter().zip(names).filter(move |(_, n)| n.contains("Mono") == yes).map(|(i, _)| *i).collect::<Vec<_>>()
        };
        for g in [GenericFamily::SansSerif, GenericFamily::Serif, GenericFamily::SystemUi] {
            fonts.collection.set_generic_families(g, mono(false).into_iter());
        }
        fonts.collection.set_generic_families(GenericFamily::Monospace, mono(true).into_iter());
        let others = names.iter().map(|n| format!(", \"{n}\"")).collect();
        Typesetter { fonts, ctx: LayoutContext::new(), others, lines: HashMap::new(), kept: 0, heights: HashMap::new() }
    }

    fn line(&mut self, f: &Font, text: &str) -> Rc<Line> {
        if let Some(l) = self.lines.get(f).and_then(|m| m.get(text)) {
            return l.clone();
        }
        // one line: its ends as blanks
        let flat: String = text.chars().map(|c| if c.is_control() { ' ' } else { c }).collect();
        let families = if f.families.is_empty() { "sans-serif" } else { &f.families };
        let stack = format!("{families}{}", self.others);
        let mut b = self.ctx.ranged_builder(&mut self.fonts, &flat, 1.0, false);
        b.push_default(StyleProperty::FontFamily(FontFamily::Source(stack.into())));
        b.push_default(StyleProperty::FontSize(f.size as f32 / 100.0));
        b.push_default(StyleProperty::FontWeight(FontWeight::new(f.weight as f32)));
        b.push_default(StyleProperty::FontStyle(if f.italic { FontStyle::Italic } else { FontStyle::Normal }));
        b.push_default(StyleProperty::Brush(BrushIndex(0)));
        let mut layout = b.build(&flat);
        layout.break_all_lines(None);
        let baseline = layout.get(0).map_or(0.0, |l| l.metrics().baseline as f64);
        let width = if text.is_empty() { 0.0 } else { layout.full_width() as f64 };
        let l = Rc::new(Line { layout, baseline, width });
        if self.kept >= 20_000 {
            self.lines.clear();
            self.kept = 0;
        }
        self.kept += 1;
        self.lines.entry(f.clone()).or_default().insert(text.to_string(), l.clone());
        l
    }

    /// a font's own ascent and descent, whatever the text's characters
    fn height(&mut self, f: &Font) -> (f64, f64) {
        if let Some(h) = self.heights.get(f) {
            return *h;
        }
        let l = self.line(f, "x");
        let h = l.layout.get(0).map_or((0.0, 0.0), |l| (l.metrics().ascent as f64, l.metrics().descent as f64));
        self.heights.insert(f.clone(), h);
        h
    }
}

// ---- the widget ----

/// a canvas shown: as big as its place (else its width and height), what
/// Canvases::picture gave it; it takes the keyboard's focus with input 1
pub struct CanvasView {
    picture: Picture,
    size: (Option<f64>, Option<f64>),
    input: bool,
}

impl CanvasView {
    pub fn new(n: &crate::scene::Node) -> CanvasView {
        CanvasView { picture: Picture::new(), size: (n.num("width"), n.num("height")), input: n.prop("input") == Some("1") }
    }

    /// another picture, different in part only (None: all of it)
    pub fn show(this: &mut WidgetMut<'_, CanvasView>, p: Picture, part: Option<Rect>) {
        this.widget.picture = p;
        match part {
            Some(r) => this.ctx.request_paint_part(r),
            None => this.ctx.request_paint_only(),
        }
    }

    pub fn set(this: &mut WidgetMut<'_, CanvasView>, n: &crate::scene::Node) {
        let size = (n.num("width"), n.num("height"));
        this.widget.input = n.prop("input") == Some("1");
        if this.widget.size != size {
            this.widget.size = size;
            this.ctx.request_layout();
        }
    }
}

impl Widget for CanvasView {
    type Action = ();

    fn on_pointer_event(&mut self, ctx: &mut EventCtx<'_>, _props: &mut PropertiesMut<'_>, event: &PointerEvent) {
        if self.input && matches!(event, PointerEvent::Down(..)) {
            ctx.request_focus();
            ctx.set_handled();
        }
    }

    fn accepts_focus(&self) -> bool {
        self.input
    }

    fn register_children(&mut self, _ctx: &mut RegisterCtx<'_>) {}

    fn measure(&mut self, _ctx: &mut MeasureCtx<'_>, _props: &PropertiesRef<'_>, axis: Axis, req: LenReq, _cross: Option<Length>) -> Length {
        let own = match axis {
            Axis::Horizontal => self.size.0,
            Axis::Vertical => self.size.1,
        };
        match (own, req) {
            (Some(v), _) => Length::px(v.clamp(0.0, 100_000.0)),
            (None, LenReq::FitContent(space)) => space,
            _ => Length::px(0.0),
        }
    }

    fn layout(&mut self, ctx: &mut LayoutCtx<'_>, _props: &PropertiesRef<'_>, size: Size) {
        ctx.set_clip_path(size.to_rect());
    }

    fn paint(&mut self, _ctx: &mut PaintCtx<'_>, _props: &PropertiesRef<'_>, painter: &mut Painter<'_>) {
        painter.replay(&self.picture);
    }

    fn accessibility_role(&self) -> Role {
        Role::Canvas
    }

    fn accessibility(&mut self, _ctx: &mut AccessCtx<'_>, _props: &PropertiesRef<'_>, _node: &mut Node) {}

    fn children_ids(&self) -> ChildrenIds {
        ChildrenIds::new()
    }
}

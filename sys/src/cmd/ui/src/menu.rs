// A menu node shown (ui(4): menu, item): a layer of ui's own over the window,
// opened by button 3 on a node with the property menu, or by a click on a
// button with it. Masonry's own menu layer (SelectorMenu) answers only the
// select that made it; this one tells ui (Chose) what was picked, which row
// is hot (a submenu opens from it) and when it is to close.
//
// Rows: an item (its text, a hint at the right such as a key, a check mark
// for checked 0 or 1, greyed when disabled), a submenu (its text and an
// arrow) or a divider. The pointer or the keys (ui gives them to the
// deepest menu open: Menu::key) make a row hot; button 1 or 3 released on
// an item picks it, so a press, a drag and a release picks as in rio, and a
// click on the item after the menu opened does too.

use masonry::accesskit::{Node, Role};
use masonry::core::{
    AccessCtx, ChildrenIds, EventCtx, Layer, LayoutCtx, MeasureCtx, NewWidget, PaintCtx, PointerButtonEvent, PointerEvent,
    PropertiesMut, PropertiesRef, RegisterCtx, StyleProperty, Widget, WidgetMut, WidgetPod,
};
use masonry::imaging::Painter;
use masonry::kurbo::{Axis, Point, Size};
use masonry::layout::{AsUnit, LayoutSize, LenDef, LenReq, Length, SizeDef};
use masonry::properties::Padding;
use masonry::widgets::{Divider, Label};

/// a row of a menu as the scene has it
pub enum Row {
    Item { node: String, text: String, hint: String, checked: Option<bool>, disabled: bool },
    Sub { node: String, text: String, disabled: bool },
    Line,
}

/// what a menu tells ui (an action of its layer)
#[derive(Debug)]
pub enum Chose {
    /// the item node picked: ui closes the menus and tells the client
    Pick(String),
    /// the menu at depth has another row hot: a submenu's (its node), to open
    /// at (the window's logical pixels), or none (the deeper menus close);
    /// keys: opened by the keys (its first row hot then)
    Hot { depth: usize, sub: Option<(String, Point)>, keys: bool },
    /// esc, left in a submenu: the menu at depth closes, those in it too
    Close(usize),
}

/// the pointer must go this far after the menu opened before a release picks
/// (the release of the press that opened it lies on its first row)
const SLACK: f64 = 4.0;

/// the mark column's width, the gap before a hint
const MARK: f64 = 18.0;
const GAP: f64 = 24.0;

/// a row of a menu that is no divider: its mark, its text, at its right the
/// hint or a submenu's arrow
pub struct MenuItem {
    mark: Option<WidgetPod<Label>>,
    text: WidgetPod<Label>,
    right: Option<WidgetPod<Label>>,
}

impl MenuItem {
    fn new(mark: Option<&str>, text: &str, right: &str, styles: &[StyleProperty]) -> MenuItem {
        let label = |t: &str| {
            let mut l = Label::new(t.to_string());
            for s in styles {
                l = l.with_style(s.clone());
            }
            WidgetPod::new(l)
        };
        MenuItem { mark: mark.map(label), text: label(text), right: (!right.is_empty()).then(|| label(right)) }
    }

    fn parts(&mut self) -> impl Iterator<Item = &mut WidgetPod<Label>> {
        self.mark.iter_mut().chain(std::iter::once(&mut self.text)).chain(self.right.iter_mut())
    }
}

impl Widget for MenuItem {
    type Action = ();

    fn register_children(&mut self, ctx: &mut RegisterCtx<'_>) {
        for p in self.parts() {
            ctx.register_child(p);
        }
    }

    fn measure(&mut self, ctx: &mut MeasureCtx<'_>, _props: &PropertiesRef<'_>, axis: Axis, _len_req: LenReq, _cross: Option<Length>) -> Length {
        let context = LayoutSize::maybe(axis.cross(), None);
        let mut len = |c: &mut WidgetPod<Label>| ctx.compute_length(c, LenDef::MaxContent, context, axis, None).get();
        let (m, t) = (self.mark.as_mut().map(&mut len), len(&mut self.text));
        let r = self.right.as_mut().map(&mut len);
        match axis {
            Axis::Horizontal => (m.map_or(0.0, |_| MARK) + t + r.map_or(0.0, |r| GAP + r)).px(),
            Axis::Vertical => t.max(m.unwrap_or(0.0)).max(r.unwrap_or(0.0)).px(),
        }
    }

    fn layout(&mut self, ctx: &mut LayoutCtx<'_>, _props: &PropertiesRef<'_>, size: Size) {
        let mut x = 0.0;
        let mid = |s: Size| ((size.height - s.height) / 2.0).max(0.0);
        if let Some(m) = &mut self.mark {
            let s = ctx.compute_size(m, SizeDef::fit(size), size.into());
            ctx.run_layout(m, s);
            ctx.place_child(m, Point::new(0.0, mid(s)));
            x = MARK;
        }
        if let Some(r) = &mut self.right {
            let s = ctx.compute_size(r, SizeDef::fit(size), size.into());
            ctx.run_layout(r, s);
            ctx.place_child(r, Point::new((size.width - s.width).max(x), mid(s)));
        }
        let s = ctx.compute_size(&mut self.text, SizeDef::fit(size), size.into());
        ctx.run_layout(&mut self.text, s);
        ctx.place_child(&mut self.text, Point::new(x, mid(s)));
        ctx.derive_baselines(&self.text);
    }

    fn paint(&mut self, _ctx: &mut PaintCtx<'_>, _props: &PropertiesRef<'_>, _painter: &mut Painter<'_>) {}

    fn accessibility_role(&self) -> Role {
        Role::MenuItem
    }

    fn accessibility(&mut self, _ctx: &mut AccessCtx<'_>, _props: &PropertiesRef<'_>, _node: &mut Node) {}

    fn children_ids(&self) -> ChildrenIds {
        let mut v = Vec::new();
        v.extend(self.mark.as_ref().map(|m| m.id()));
        v.push(self.text.id());
        v.extend(self.right.as_ref().map(|r| r.id()));
        ChildrenIds::from_slice(&v)
    }
}

/// a menu open: its rows' widgets (an item a MenuItem, a divider a Divider),
/// a widget a row, in the menu node's order
pub struct Menu {
    depth: usize,
    rows: Vec<Row>,
    children: Vec<WidgetPod<dyn Widget>>,
    hot: Option<usize>,
    tops: Vec<(f64, f64)>, // each row's top and bottom (layout)
    width: f64,
    start: Option<Point>, // where the pointer was first seen in it
    armed: bool,          // a release picks: not opened by a press still held, or the pointer went SLACK from start, or a press in it
}

impl Menu {
    /// a menu of rows at depth (0 the menu opened, 1 a submenu of it, ...),
    /// its text in styles (the menu node's font, fontsize, ...); held: opened
    /// by a press still held (its release on the menu picks nothing)
    pub fn new(depth: usize, rows: Vec<Row>, styles: &[StyleProperty], held: bool) -> Menu {
        let marks = rows.iter().any(|r| matches!(r, Row::Item { checked: Some(_), .. }));
        let children = rows
            .iter()
            .map(|r| match r {
                Row::Item { text, hint, checked, disabled, .. } => {
                    let mark = marks.then_some(if *checked == Some(true) { "✓" } else { "" });
                    let mut w = NewWidget::new(MenuItem::new(mark, text, hint, styles));
                    w.options.disabled = *disabled;
                    w.erased().to_pod()
                }
                Row::Sub { text, disabled, .. } => {
                    let mut w = NewWidget::new(MenuItem::new(marks.then_some(""), text, "›", styles));
                    w.options.disabled = *disabled;
                    w.erased().to_pod()
                }
                // a divider with room around it
                Row::Line => NewWidget::new(Divider::horizontal())
                    .with_props(Padding::from_vh(4.px(), 8.px()))
                    .erased()
                    .to_pod(),
            })
            .collect();
        Menu { depth, rows, children, hot: None, tops: Vec::new(), width: 0.0, start: None, armed: !held }
    }

    fn takes(&self, i: usize) -> bool {
        matches!(self.rows.get(i), Some(Row::Item { disabled: false, .. } | Row::Sub { disabled: false, .. }))
    }

    /// row i hot (or none): shown so (the class #hot: ui's look), and told
    fn sethot(this: &mut WidgetMut<'_, Menu>, i: Option<usize>, at: Option<Point>, keys: bool) {
        if this.widget.hot == i {
            return;
        }
        if let Some(o) = this.widget.hot {
            let c = &mut this.widget.children[o];
            this.ctx.get_mut(c).ctx.remove_class("#hot");
        }
        if let Some(n) = i {
            let c = &mut this.widget.children[n];
            this.ctx.get_mut(c).ctx.add_class("#hot");
        }
        this.widget.hot = i;
        let sub = match i.and_then(|n| this.widget.rows.get(n)) {
            Some(Row::Sub { node, disabled: false, .. }) => at.map(|p| (node.clone(), p)),
            _ => None,
        };
        let depth = this.widget.depth;
        this.ctx.submit_action::<Chose>(Chose::Hot { depth, sub, keys });
    }

    /// where a submenu of row i opens: at the row's right, its top (the window's
    /// logical pixels)
    fn subat(this: &WidgetMut<'_, Menu>, i: usize) -> Point {
        let y = this.widget.tops.get(i).map_or(0.0, |t| t.0);
        this.ctx.to_window(Point::new(this.ctx.border_box().x1, y))
    }

    /// a key of the menu: up, down, home, end move the hot row, enter
    /// picks it (a submenu's: opens it), right opens a submenu, left and esc
    /// close this one; whether it took the key
    pub fn key(this: &mut WidgetMut<'_, Menu>, name: &str) -> bool {
        let n = this.widget.rows.len();
        let mv = |w: &Menu, from: Option<usize>, back: bool| -> Option<usize> {
            let mut i = from;
            for _ in 0..n {
                i = Some(match (i, back) {
                    (None, false) => 0,
                    (None, true) => n - 1,
                    (Some(j), false) => (j + 1) % n,
                    (Some(j), true) => (j + n - 1) % n,
                });
                if w.takes(i.unwrap()) {
                    return i;
                }
            }
            None
        };
        let hot = this.widget.hot;
        match name {
            "down" | "up" | "home" | "end" => {
                let to = match name {
                    "down" => mv(this.widget, hot, false),
                    "up" => mv(this.widget, hot, true),
                    "home" => mv(this.widget, None, false),
                    _ => mv(this.widget, None, true),
                };
                // a submenu opens by right or enter only
                Self::sethot(this, to, None, true);
            }
            "enter" | "right" => match hot.map(|i| (i, &this.widget.rows[i])) {
                Some((i, Row::Sub { disabled: false, .. })) => {
                    let at = Self::subat(this, i);
                    this.widget.hot = None;
                    Self::sethot(this, Some(i), Some(at), true);
                }
                Some((_, Row::Item { node, disabled: false, .. })) if name != "right" => {
                    let node = node.clone();
                    this.ctx.submit_action::<Chose>(Chose::Pick(node));
                }
                _ => {}
            },
            "left" if this.widget.depth > 0 => {
                let d = this.widget.depth;
                this.ctx.submit_action::<Chose>(Chose::Close(d));
            }
            "esc" => {
                let d = this.widget.depth;
                this.ctx.submit_action::<Chose>(Chose::Close(d));
            }
            _ => return false,
        }
        true
    }

    /// the first row that takes the keyboard hot (a submenu opened by keys)
    pub fn first(this: &mut WidgetMut<'_, Menu>) {
        Self::key(this, "home");
    }

    /// the row under p (the menu's own coordinates)
    fn row(&self, p: Point) -> Option<usize> {
        (p.x >= 0.0 && p.x < self.width).then(|| self.tops.iter().position(|t| p.y >= t.0 && p.y < t.1)).flatten()
    }
}

impl Widget for Menu {
    type Action = Chose;

    fn on_pointer_event(&mut self, ctx: &mut EventCtx<'_>, _props: &mut PropertiesMut<'_>, event: &PointerEvent) {
        let (pos, up) = match event {
            PointerEvent::Move(u) => (u.current.position, false),
            PointerEvent::Up(PointerButtonEvent { state, .. }) => (state.position, true),
            PointerEvent::Down(..) => {
                self.armed = true;
                return;
            }
            _ => return,
        };
        let local = ctx.local_position(pos);
        let start = *self.start.get_or_insert(local);
        if (local - start).hypot() >= SLACK {
            self.armed = true;
        }
        let row = self.row(local).filter(|i| self.takes(*i));
        if up {
            if !self.armed {
                return;
            }
            match row.map(|i| &self.rows[i]) {
                Some(Row::Item { node, .. }) => ctx.submit_action::<Chose>(Chose::Pick(node.clone())),
                // a release on a submenu's row leaves it open, as a hover
                _ => {}
            }
            return;
        }
        if row != self.hot {
            ctx.mutate_self_later(move |mut w| {
                let mut m = w.downcast::<Menu>();
                let at = row.map(|i| Menu::subat(&m, i));
                Menu::sethot(&mut m, row, at, false);
            });
        }
    }

    fn register_children(&mut self, ctx: &mut RegisterCtx<'_>) {
        for c in &mut self.children {
            ctx.register_child(c);
        }
    }

    fn measure(&mut self, ctx: &mut MeasureCtx<'_>, _props: &PropertiesRef<'_>, axis: Axis, _len_req: LenReq, _cross: Option<Length>) -> Length {
        let context = LayoutSize::maybe(axis.cross(), None);
        let mut len = 0.0f64;
        for c in &mut self.children {
            let l = ctx.compute_length(c, LenDef::MaxContent, context, axis, None).get();
            len = match axis {
                Axis::Horizontal => len.max(l),
                Axis::Vertical => len + l,
            };
        }
        len.px()
    }

    fn layout(&mut self, ctx: &mut LayoutCtx<'_>, _props: &PropertiesRef<'_>, size: Size) {
        let mut y = 0.0;
        self.tops.clear();
        self.width = size.width;
        for c in &mut self.children {
            let def = SizeDef::new(LenDef::Fixed(size.width.px()), LenDef::MaxContent);
            let s = ctx.compute_size(c, def, size.into());
            ctx.run_layout(c, s);
            ctx.place_child(c, Point::new(0.0, y));
            self.tops.push((y, y + s.height));
            y += s.height;
        }
    }

    fn paint(&mut self, _ctx: &mut PaintCtx<'_>, _props: &PropertiesRef<'_>, _painter: &mut Painter<'_>) {}

    fn accessibility_role(&self) -> Role {
        Role::Menu
    }

    fn accessibility(&mut self, _ctx: &mut AccessCtx<'_>, _props: &PropertiesRef<'_>, _node: &mut Node) {}

    fn children_ids(&self) -> ChildrenIds {
        self.children.iter().map(|c| c.id()).collect()
    }

    fn as_layer(&mut self) -> Option<&mut dyn Layer> {
        Some(self)
    }
}

impl Layer for Menu {
    // a press outside every menu open closes them: ui sees it (Gui::menus)
    fn capture_pointer_event(&mut self, _ctx: &mut EventCtx<'_>, _props: &mut PropertiesMut<'_>, _event: &PointerEvent) {}
}

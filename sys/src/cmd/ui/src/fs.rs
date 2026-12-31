// SPDX-License-Identifier: MIT
//
// ui's files (ui(4)):
//
//	ctl		written: a transaction of the scene (scene.rs); read: where
//			the window's contents are on the screen: x y width height
//	event		read: a line an event (click id, text id ..., check id 0|1,
//			slide id v, enter id ..., close); each open from then on;
//			a read waits for one (Tflush ends the wait)
//	tree		read: the scene in ctl's language
//	renderer	read: what draws the window: gpu adapter, or cpu
//	nodes/id/kind	the node's kind
//	nodes/id/props	its properties, "key value" a line; written: set
//	nodes/id/children
//	nodes/id/rect	where it is in the window: x0 y0 x1 y1 (after the last frame)
//	measure		written: size weight italic 'families' 'text' lines; read: width
//			ascent descent of each, as a canvas draws it
//	nodes/id/draw	a canvas' patches, written (canvas.rs); read: how many
//			patches and operations it keeps
//	nodes/id/image	an image node's picture, written (PNG or image(6)), taken
//			when the file is closed; read: its width and height
//
// A synchronous server (one thread: ui's), as wsys' is.

use std::collections::{BTreeMap, HashMap, VecDeque};

use ninep::{self, Dir, Qid, R, T, DMDIR, QTDIR};
use crate::canvas::{Canvases, num};
use crate::scene::{Change, Kind, Scene, ROOT};

const MAXEVENTS: usize = 256;
const MAXINPUT: usize = 16384;

#[derive(Clone, Debug, PartialEq)]
enum Path {
    Root,
    Ctl,
    Event,
    Tree,
    Renderer,
    Frames,
    Measure, // text measured as a canvas draws it (canvas.rs)
    Layers, // Masonry's layers open: a select's list, a tooltip (ui(4))
    Nodes,
    Node(String),
    NodeFile(String, &'static str),
}

struct Fid {
    path: Path,
    open: bool,
    data: Option<Vec<u8>>, // what an open file reads: taken at open
    events: VecDeque<String>,
    picture: Option<Vec<u8>>, // nodes/id/image: what was written, decoded when closed
    // ctl, props: the start of a write devmnt split into Twrites of iounit
    // bytes (one of a full iounit not ending a line goes on), applied
    // whole with its last one: ui(4)'s write, all or none
    partial: Vec<u8>,
    // ctl: a write begun with a line "begin", until its line "end" (any
    // number of Twrites): one transaction for sure, libui's frame
    txn: bool,
}

impl Fid {
    fn new(path: Path) -> Fid {
        Fid { path, open: false, data: None, events: VecDeque::new(), picture: None, partial: Vec::new(), txn: false }
    }
}

pub struct Fs {
    fids: HashMap<u32, Fid>,
    pending: Vec<(u16, u32, u32)>, // reads of event waiting: tag, fid, count
    nums: BTreeMap<String, u64>,   // nodes' qid paths
    next: u64,
    pub scene: Scene,
    pub changes: Vec<Change>,
    pub canvases: Canvases, // what canvas nodes draw (nodes/id/draw)
    pub size: (u32, u32),
    pub origin: (i32, i32),
    pub renderer: String, // "gpu adapter" or "cpu"
    pub frames: u64,      // the frames drawn (frames: the pace of what moves, for tests)
    pub rects: HashMap<String, [i32; 4]>, // the widgets' places, as the last frame had them
    pub layers: BTreeMap<String, Vec<String>>, // Masonry's layers open, by window (its node), as its last frame had them (main.rs)
    uid: String,
    msize: u32,
}

const NODEFILES: [&str; 6] = ["kind", "props", "children", "rect", "image", "draw"];

impl Fs {
    pub fn new(uid: &str) -> Fs {
        Fs {
            fids: HashMap::new(),
            pending: Vec::new(),
            nums: BTreeMap::new(),
            next: 100,
            scene: Scene::new(),
            changes: Vec::new(),
            canvases: Canvases::default(),
            size: (0, 0),
            origin: (0, 0),
            renderer: String::new(),
            frames: 0,
            rects: HashMap::new(),
            layers: BTreeMap::new(),
            uid: uid.to_string(),
            msize: 8192 + ninep::IOHDRSZ,
        }
    }

    fn num(&mut self, id: &str) -> u64 {
        if let Some(n) = self.nums.get(id) {
            return *n;
        }
        self.next += 8;
        self.nums.insert(id.to_string(), self.next);
        self.next
    }

    fn qid(&mut self, p: &Path) -> Qid {
        let (ty, path) = match p {
            Path::Root => (QTDIR, 1),
            Path::Ctl => (0, 2),
            Path::Event => (0, 3),
            Path::Tree => (0, 4),
            Path::Renderer => (0, 6),
            Path::Frames => (0, 7),
            Path::Layers => (0, 8),
            Path::Measure => (0, 9),
            Path::Nodes => (QTDIR, 5),
            Path::Node(id) => (QTDIR, self.num(id)),
            Path::NodeFile(id, f) => (0, self.num(id) + 1 + NODEFILES.iter().position(|x| x == f).unwrap() as u64),
        };
        Qid { ty, vers: 0, path }
    }

    fn name(p: &Path) -> String {
        match p {
            Path::Root => "/".into(),
            Path::Ctl => "ctl".into(),
            Path::Event => "event".into(),
            Path::Tree => "tree".into(),
            Path::Renderer => "renderer".into(),
            Path::Frames => "frames".into(),
            Path::Layers => "layers".into(),
            Path::Measure => "measure".into(),
            Path::Nodes => "nodes".into(),
            Path::Node(id) => id.clone(),
            Path::NodeFile(_, f) => f.to_string(),
        }
    }

    fn dir(&mut self, p: &Path) -> Dir {
        let qid = self.qid(p);
        let mode = match p {
            Path::Root | Path::Nodes | Path::Node(_) => DMDIR | 0o555,
            Path::Ctl | Path::Measure | Path::NodeFile(_, "props" | "image" | "draw") => 0o666,
            _ => 0o444,
        };
        Dir { qid, mode, length: 0, name: Self::name(p), uid: self.uid.clone(), mtime: 0 }
    }

    fn exists(&self, p: &Path) -> bool {
        match p {
            Path::Node(id) | Path::NodeFile(id, _) => self.scene.nodes.contains_key(id),
            _ => true,
        }
    }

    fn walk1(&self, p: &Path, name: &str) -> Option<Path> {
        if name == ".." {
            return Some(match p {
                Path::NodeFile(id, _) => Path::Node(id.clone()),
                Path::Node(_) => Path::Nodes,
                _ => Path::Root,
            });
        }
        let q = match p {
            Path::Root => match name {
                "ctl" => Path::Ctl,
                "event" => Path::Event,
                "tree" => Path::Tree,
                "renderer" => Path::Renderer,
                "frames" => Path::Frames,
                "layers" => Path::Layers,
                "measure" => Path::Measure,
                "nodes" => Path::Nodes,
                _ => return None,
            },
            Path::Nodes => Path::Node(name.to_string()),
            Path::Node(id) => {
                let f = NODEFILES.iter().find(|f| **f == name)?;
                Path::NodeFile(id.clone(), f)
            }
            _ => return None,
        };
        self.exists(&q).then_some(q)
    }

    fn children(&self, p: &Path) -> Vec<Path> {
        match p {
            Path::Root => vec![Path::Ctl, Path::Event, Path::Tree, Path::Renderer, Path::Frames, Path::Layers, Path::Measure, Path::Nodes],
            Path::Nodes => self.scene.nodes.keys().map(|k| Path::Node(k.clone())).collect(),
            Path::Node(id) => NODEFILES.iter().map(|f| Path::NodeFile(id.clone(), f)).collect(),
            _ => vec![],
        }
    }

    fn content(&self, p: &Path) -> Vec<u8> {
        match p {
            Path::Ctl => format!("{} {} {} {}\n", self.origin.0, self.origin.1, self.size.0, self.size.1).into_bytes(),
            Path::Tree => self.scene.dump().into_bytes(),
            Path::Renderer => format!("{}\n", self.renderer).into_bytes(),
            Path::Frames => format!("{}\n", self.frames).into_bytes(),
            // ui's window's first, then each window node's, its id last
            Path::Layers => {
                let mut s = String::new();
                for l in self.layers.get(ROOT).into_iter().flatten() {
                    s += &format!("{l}\n");
                }
                for (w, ls) in self.layers.iter().filter(|(w, _)| w.as_str() != ROOT) {
                    for l in ls {
                        s += &format!("{l} {w}\n");
                    }
                }
                s.into_bytes()
            }
            Path::NodeFile(id, f) => {
                let Some(n) = self.scene.nodes.get(id) else { return vec![] };
                match *f {
                    "kind" => format!("{}\n", n.kind.name()),
                    "props" => n.props.iter().map(|(k, v)| format!("{k} {}\n", crate::scene::evquote(v))).collect(),
                    "rect" => match self.rects.get(id) {
                        Some(r) => format!("{} {} {} {}\n", r[0], r[1], r[2], r[3]),
                        None => String::new(),
                    },
                    "draw" if n.kind == Kind::Canvas => self.canvases.stat(id),
                    "image" => match (self.scene.images.get(id), self.scene.svgs.get(id)) {
                        (Some(p), _) => format!("{} {}\n", p.width, p.height),
                        (_, Some(t)) => format!("{} {}\n", t.size().width(), t.size().height()),
                        _ => String::new(),
                    },
                    _ => n.children.iter().map(|c| format!("{c}\n")).collect(),
                }
                .into_bytes()
            }
            _ => vec![],
        }
    }

    /// an event for the clients reading event; their waiting reads answered
    pub fn event(&mut self, line: String) -> Vec<Vec<u8>> {
        for f in self.fids.values_mut() {
            if f.open && f.path == Path::Event {
                // the oldest goes; a canvas' input stays (a key or a release
                // lost is worse than a late one) up to a bound of its own
                if f.events.len() >= MAXEVENTS {
                    match f.events.iter().position(|e| !e.starts_with("input ")) {
                        Some(i) => _ = f.events.remove(i),
                        None if f.events.len() >= MAXINPUT => _ = f.events.pop_front(),
                        None => {}
                    }
                }
                f.events.push_back(line.clone());
            }
        }
        self.answer()
    }

    /// a canvas' event that replaces its last one while that is unread (the
    /// pointer's place, the size): `input id what ...`, with key the words
    /// that must be the same
    pub fn latest(&mut self, key: &str, rest: &str) -> Vec<Vec<u8>> {
        for f in self.fids.values_mut() {
            if f.open && f.path == Path::Event && f.events.back().is_some_and(|e| e.starts_with(key)) {
                f.events.pop_back();
            }
        }
        self.event(format!("{key}{rest}"))
    }

    /// a canvas' wheel: added to the last event while that is unread
    pub fn wheel(&mut self, id: &str, dx: f64, dy: f64, x: f64, y: f64, mods: &str) -> Vec<Vec<u8>> {
        let key = format!("input {id} wheel ");
        let tail = format!(" {} {} {mods}", num(x), num(y));
        for f in self.fids.values_mut().filter(|f| f.open && f.path == Path::Event) {
            let (mut dx, mut dy) = (dx, dy);
            let last = f.events.back().and_then(|e| e.strip_prefix(&key)).map(|e| e.split(' ').collect::<Vec<_>>());
            if let Some([a, b, _, _, m]) = last.as_deref() {
                if *m == mods {
                    dx += a.parse::<f64>().unwrap_or(0.0);
                    dy += b.parse::<f64>().unwrap_or(0.0);
                    f.events.pop_back();
                }
            }
            f.events.push_back(format!("{key}{} {}{tail}", num(dx), num(dy)));
        }
        self.answer()
    }

    fn answer(&mut self) -> Vec<Vec<u8>> {
        let mut out = Vec::new();
        let mut i = 0;
        while i < self.pending.len() {
            let (tag, fid, count) = self.pending[i];
            let Some(f) = self.fids.get_mut(&fid) else {
                self.pending.remove(i);
                continue;
            };
            if f.events.is_empty() {
                i += 1;
                continue;
            }
            // whole lines, as many as fit
            let mut b = Vec::new();
            while let Some(e) = f.events.front() {
                let l = format!("{e}\n");
                if !b.is_empty() && b.len() + l.len() > count as usize {
                    break;
                }
                if l.len() > count as usize {
                    // longer than the read (a paste over 8 KiB): its start now,
                    // the rest stays first, for the next read (it was cut, and
                    // the next event glued to it was lost; a read of 0 took all)
                    let mut k = count as usize;
                    while k > 0 && !e.is_char_boundary(k.min(e.len())) {
                        k -= 1;
                    }
                    let k = k.min(e.len());
                    b.extend_from_slice(&e.as_bytes()[..k]);
                    let rest = e[k..].to_string();
                    *f.events.front_mut().unwrap() = rest;
                    break;
                }
                b.extend_from_slice(l.as_bytes());
                f.events.pop_front();
            }
            self.pending.remove(i);
            out.push(R::new(117, tag).u32(b.len() as u32).bytes(&b).done());
        }
        out
    }

    /// a message of a client; the answers (none yet for a read that waits)
    pub fn handle(&mut self, m: &[u8]) -> Vec<Vec<u8>> {
        let Some((tag, t)) = ninep::parse(m) else {
            return vec![];
        };
        let r = |e: &str| vec![ninep::error(tag, e)];
        match t {
            T::Version { msize, version } => {
                // at least a message's header and a little (below IOHDRSZ the
                // reads' count, msize - IOHDRSZ, wrapped)
                self.msize = msize.clamp(256, 65536 + ninep::IOHDRSZ);
                self.fids.clear();
                self.pending.clear();
                let v = if version.starts_with("9P2000") { "9P2000" } else { "unknown" };
                vec![R::new(101, tag).u32(self.msize).str(v).done()]
            }
            T::Auth => r("ui: no authentication"),
            T::Attach { fid, .. } => {
                let q = self.qid(&Path::Root);
                self.fids.insert(fid, Fid::new(Path::Root));
                vec![R::new(105, tag).qid(q).done()]
            }
            T::Flush { oldtag } => {
                // a waiting read let go: answered no more
                self.pending.retain(|p| p.0 != oldtag);
                vec![R::new(109, tag).done()]
            }
            T::Walk { fid, newfid, names } => {
                let Some(f) = self.fids.get(&fid) else { return r("unknown fid") };
                if f.open {
                    return r("walk of an open file");
                }
                let mut p = f.path.clone();
                let mut qids = Vec::new();
                for n in &names {
                    match self.walk1(&p, n) {
                        Some(q) => {
                            p = q;
                            qids.push(self.qid(&p));
                        }
                        None => break,
                    }
                }
                if qids.len() < names.len() && qids.is_empty() && !names.is_empty() {
                    return r("file does not exist");
                }
                if qids.len() == names.len() {
                    self.fids.insert(newfid, Fid::new(p));
                }
                let mut rr = R::new(111, tag).u16(qids.len() as u16);
                for q in qids {
                    rr = rr.qid(q);
                }
                vec![rr.done()]
            }
            T::Open { fid, mode } => {
                let Some(f) = self.fids.get(&fid) else { return r("unknown fid") };
                let p = f.path.clone();
                if !self.exists(&p) {
                    return r("file does not exist");
                }
                let write = mode & 3 != 0;
                let writable = match &p {
                    Path::Ctl | Path::Measure | Path::NodeFile(_, "props" | "image") => true,
                    Path::NodeFile(id, "draw") => self.scene.nodes.get(id).is_some_and(|n| n.kind == Kind::Canvas),
                    _ => false,
                };
                if write && !writable {
                    return r("permission denied");
                }
                let data = (!matches!(p, Path::Event)).then(|| self.content(&p));
                let q = self.qid(&p);
                let f = self.fids.get_mut(&fid).unwrap();
                f.open = true;
                f.data = data;
                if write && matches!(p, Path::NodeFile(_, "image")) {
                    f.picture = Some(Vec::new());
                }
                // iounit: as much as a message carries (devmnt splits a longer
                // write into Twrites of this; ctl's are put together again)
                vec![R::new(113, tag).qid(q).u32(self.msize - ninep::IOHDRSZ).done()]
            }
            T::Create => r("ui: no creating files"),
            T::Read { fid, offset, count } => {
                let count = count.min(self.msize - ninep::IOHDRSZ);
                let Some(f) = self.fids.get(&fid) else { return r("unknown fid") };
                let p = f.path.clone();
                match &p {
                    Path::Root | Path::Nodes | Path::Node(_) => {
                        // directory entries, whole, from offset (as stat(5) packs them)
                        let mut all = Vec::new();
                        for c in self.children(&p) {
                            let d = self.dir(&c);
                            all.extend_from_slice(&ninep::stat(&d));
                        }
                        let mut b = Vec::new();
                        let mut o = 0usize;
                        let mut i = 0usize;
                        while i + 2 <= all.len() {
                            let n = u16::from_le_bytes([all[i], all[i + 1]]) as usize + 2;
                            if o as u64 >= offset {
                                if b.len() + n > count as usize {
                                    break;
                                }
                                b.extend_from_slice(&all[i..i + n]);
                            }
                            o += n;
                            i += n;
                        }
                        vec![R::new(117, tag).u32(b.len() as u32).bytes(&b).done()]
                    }
                    Path::Event => {
                        self.pending.push((tag, fid, count));
                        self.answer()
                    }
                    // the answers to what was written, once each, wherever
                    // the offset is (it moved with the writes)
                    Path::Measure => {
                        let d = self.fids.get_mut(&fid).and_then(|f| f.data.as_mut());
                        let b: Vec<u8> = d.map_or_else(Vec::new, |d| d.drain(..(count as usize).min(d.len())).collect());
                        vec![R::new(117, tag).u32(b.len() as u32).bytes(&b).done()]
                    }
                    _ => {
                        let d = f.data.as_deref().unwrap_or(&[]);
                        let o = (offset as usize).min(d.len());
                        let e = (o + count as usize).min(d.len());
                        vec![R::new(117, tag).u32((e - o) as u32).bytes(&d[o..e]).done()]
                    }
                }
            }
            T::Write { fid, offset, data } => {
                let Some(f) = self.fids.get_mut(&fid) else { return r("unknown fid") };
                if let Some(pic) = f.picture.as_mut() {
                    // at its offset; the picture taken when the file is closed
                    let o = offset as usize;
                    if o > 64 << 20 {
                        return r("picture too big");
                    }
                    if pic.len() < o + data.len() {
                        pic.resize(o + data.len(), 0);
                    }
                    pic[o..o + data.len()].copy_from_slice(&data);
                    return vec![R::new(119, tag).u32(data.len() as u32).done()];
                }
                if let Path::NodeFile(id, "draw") = &f.path {
                    // patches, gathered to an "end" (canvas.rs): all or none
                    let id = id.clone();
                    f.partial.extend_from_slice(&data);
                    let begun = [&b"begin "[..], b"add "].iter().any(|w| f.partial.starts_with(&w[..w.len().min(f.partial.len())]));
                    if !begun || f.partial.len() > 64 << 20 {
                        f.partial.clear();
                        return r(if begun { "write too long" } else { "draw: begin x y w h, or add, first" });
                    }
                    if !f.partial.ends_with(b"\nend\n") {
                        return vec![R::new(119, tag).u32(data.len() as u32).done()];
                    }
                    let all = std::mem::take(&mut f.partial);
                    if !self.scene.nodes.contains_key(&id) {
                        return r("node gone");
                    }
                    return match self.canvases.write(&id, &String::from_utf8_lossy(&all)) {
                        Ok(()) => vec![R::new(119, tag).u32(data.len() as u32).done()],
                        Err(e) => r(&e),
                    };
                }
                if matches!(f.path, Path::Measure) {
                    f.partial.extend_from_slice(&data);
                    if f.partial.len() > 64 << 20 {
                        f.partial.clear();
                        return r("write too long");
                    }
                    // whole lines; the rest comes with the next write
                    let n = f.partial.iter().rposition(|b| *b == b'\n').map_or(0, |i| i + 1);
                    let lines: Vec<u8> = f.partial.drain(..n).collect();
                    return match self.canvases.measure(&String::from_utf8_lossy(&lines)) {
                        Ok(s) => {
                            f.data.get_or_insert_default().extend_from_slice(s.as_bytes());
                            vec![R::new(119, tag).u32(data.len() as u32).done()]
                        }
                        Err(e) => r(&e),
                    };
                }
                if matches!(f.path, Path::Ctl) && (f.txn || data.starts_with(b"begin\n")) {
                    // a framed transaction: gathered to its "end", applied whole
                    f.txn = true;
                    f.partial.extend_from_slice(&data);
                    if f.partial.len() > 64 << 20 {
                        f.partial.clear();
                        f.txn = false;
                        return r("write too long");
                    }
                    if !f.partial.ends_with(b"\nend\n") {
                        return vec![R::new(119, tag).u32(data.len() as u32).done()];
                    }
                    f.txn = false;
                    let all = std::mem::take(&mut f.partial);
                    let body = &all["begin\n".len()..all.len() - "end\n".len()];
                    let text = String::from_utf8_lossy(body).into_owned();
                    return match self.scene.apply(&text) {
                        Ok(ch) => {
                            self.changes.push(ch);
                            vec![R::new(119, tag).u32(data.len() as u32).done()]
                        }
                        Err(e) => r(&e),
                    };
                }
                if matches!(f.path, Path::Ctl | Path::NodeFile(_, "props")) {
                    let iounit = (self.msize - ninep::IOHDRSZ) as usize;
                    f.partial.extend_from_slice(&data);
                    if f.partial.len() > 64 << 20 {
                        f.partial.clear();
                        return r("write too long");
                    }
                    if data.len() >= iounit && !data.ends_with(b"\n") {
                        // the next Twrite of the same write(2) follows
                        return vec![R::new(119, tag).u32(data.len() as u32).done()];
                    }
                }
                let whole = std::mem::take(&mut f.partial);
                let text = String::from_utf8_lossy(if whole.is_empty() { &data } else { &whole }).into_owned();
                let cmds = match &f.path {
                    Path::Ctl => text,
                    Path::NodeFile(id, "props") => {
                        let id = id.clone();
                        text.lines()
                            .filter(|l| !l.trim().is_empty())
                            .map(|l| format!("set {id} {l}\n"))
                            .collect()
                    }
                    _ => return r("permission denied"),
                };
                match self.scene.apply(&cmds) {
                    Ok(ch) => {
                        self.changes.push(ch);
                        vec![R::new(119, tag).u32(data.len() as u32).done()]
                    }
                    Err(e) => r(&e),
                }
            }
            T::Clunk { fid } => {
                let f = self.fids.remove(&fid);
                self.pending.retain(|p| p.1 != fid);
                // an image node's picture, written: decoded now
                if let Some(Fid { path: Path::NodeFile(id, _), picture: Some(b), .. }) = f {
                    // an svg node's: SVG (usvg's tree, its text with the fonts it has)
                    if self.scene.nodes.get(&id).is_some_and(|n| n.kind == crate::scene::Kind::Svg) {
                        return match resvg::usvg::Tree::from_data(&b, &resvg::usvg::Options::default()) {
                            Ok(t) => {
                                self.scene.svgs.insert(id.clone(), std::sync::Arc::new(t));
                                self.changes.push(Change { props: vec![id], ..Default::default() });
                                vec![R::new(121, tag).done()]
                            }
                            Err(e) => r(&format!("svg: {e}")),
                        };
                    }
                    match crate::image::decode(&b) {
                        Ok(p) if self.scene.nodes.contains_key(&id) => {
                            self.scene.images.insert(id.clone(), std::sync::Arc::new(p));
                            self.changes.push(Change { props: vec![id], ..Default::default() });
                        }
                        Ok(_) => return r("node gone"),
                        Err(e) => return r(&e),
                    }
                }
                vec![R::new(121, tag).done()]
            }
            T::Remove { fid } => {
                self.fids.remove(&fid);
                r("ui: no removing files")
            }
            T::Stat { fid } => {
                let Some(f) = self.fids.get(&fid) else { return r("unknown fid") };
                let p = f.path.clone();
                if !self.exists(&p) {
                    return r("file does not exist");
                }
                let d = self.dir(&p);
                let st = ninep::stat(&d);
                vec![R::new(125, tag).u16(st.len() as u16).bytes(&st).done()]
            }
            T::Wstat => r("ui: no wstat"),
        }
    }
}

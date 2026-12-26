// Copyright 2025 the Xilem Authors
// SPDX-License-Identifier: Apache-2.0
//
// ui's window on the GPU: Masonry's frame drawn by vello on wgpu's Vulkan
// (Mesa's libvulkan.a, VK_PLAN9_surface) into a texture of its own, copied
// onto the window's surface, presented. After masonry_winit's vello_util.rs
// and event_loop_runner.rs (the surface, its format and alpha, the
// intermediate texture vello's compute shaders need, the blit): one device
// for all of ui's windows (Shared), a surface each.

use std::cell::{Cell, RefCell};
use std::future::Future;
use std::rc::Rc;
use std::sync::Arc;
use std::task::{Context, Poll, Waker};

use masonry_imaging::PreparedFrame;
use masonry_imaging::texture_render::{RenderTarget, Renderer};
use wgpu::util::TextureBlitter;
use winit::window::Window;

/// what all of ui's windows on the GPU share: one device and its queue,
/// vello's renderer (its pipelines and image atlas, made once), the blits.
/// Made by the first window; another window takes it (a dialog: its surface
/// only, no Vulkan instance, device or pipelines of its own: ~all of the
/// time it took to open), unless its device is lost or cannot present there
pub struct Shared {
    instance: wgpu::Instance,
    adapter: wgpu::Adapter,
    device: wgpu::Device,
    queue: wgpu::Queue,
    renderer: RefCell<Renderer>,
    blitters: RefCell<Vec<(wgpu::TextureFormat, TextureBlitter)>>, // by the surface's format
    pub name: String,
    cache: RefCell<Option<(wgpu::PipelineCache, std::path::PathBuf, Option<Vec<u8>>)>>, // vello's pipelines, kept across starts (with the data read)
    saved: Cell<bool>, // the cache's data written after the first frame
    lost: Arc<std::sync::atomic::AtomicBool>, // the device lost (its driver gone): ui makes its painters anew
}

/// a window on the GPU: its surface, vello's picture of it
pub struct Gpu {
    surface: wgpu::Surface<'static>,
    config: wgpu::SurfaceConfiguration,
    target: wgpu::Texture,
    view: wgpu::TextureView,
    part: Option<(u32, u32, wgpu::Texture, wgpu::TextureView)>, // a damaged part's (its size), drawn alone
    pub name: String,
    shared: Rc<Shared>, // last: the surface goes before the device it was made on
}

/// where the pipeline cache of this adapter is kept: $home/lib/ui/cache (the
/// user's only), a file by vendor, device and driver (another driver's data
/// would be refused by the driver anyway: Vulkan's pipelineCacheUUID)
fn cachepath(info: &wgpu::AdapterInfo) -> Option<std::path::PathBuf> {
    let key = wgpu::util::pipeline_cache_key(info)?;
    let home = std::env::var("home").ok()?;
    let mut h: u64 = 0xcbf29ce484222325; // FNV-1a of the driver's name and version
    for b in info.driver.bytes().chain(info.driver_info.bytes()) {
        h = (h ^ b as u64).wrapping_mul(0x100000001b3);
    }
    Some(std::path::Path::new(&home).join("lib/ui/cache").join(format!("{key}_{h:016x}")))
}

/// the cache's data into its file, in a thread of its own (the write may be
/// slow, a file server far away: 1.5 s for 190 KB in QEMU's root), and only
/// when it is new or has grown (pipelines added; the driver's data of the same
/// pipelines differs by a few bytes from start to start): a new file in the
/// same directory, then
/// renamed. Plan 9's wstat refuses an existing name, so std's rename removes
/// the old file first: a ui starting just then finds none, a cache miss (its
/// pipelines compiled anew), never half a file. Errors are only a miss too
fn savecache(cache: wgpu::PipelineCache, path: std::path::PathBuf, read: Option<Vec<u8>>) {
    std::thread::spawn(move || {
        let Some(data) = cache.get_data() else { return };
        if read.is_some_and(|r| data.len() <= r.len()) {
            return;
        }
        writecache(&data, &path);
    });
}

fn writecache(data: &[u8], path: &std::path::Path) {
    let Some(dir) = path.parent() else { return };
    if !dir.exists() {
        if std::fs::create_dir_all(dir).is_err() {
            return;
        }
        use std::os::plan9::fs::PermissionsExt;
        let _ = std::fs::set_permissions(dir, std::fs::Permissions::from_mode(0o700));
    }
    let tmp = path.with_extension("new");
    if std::fs::write(&tmp, data).is_ok() && std::fs::rename(&tmp, path).is_ok() {
        crate::mark("pipeline cache saved");
    } else {
        let _ = std::fs::remove_file(&tmp);
    }
}

/// whether a GPU driver serves a GPU (gpu(4): /shr/gpu.user/N, else
/// /shr/gpu/N, as Mesa's plan9_gpudir looks): without one, Vulkan's try
/// (an instance, no adapter: ~30 ms on VESA) is left out
pub fn present() -> bool {
    let user = std::fs::read_to_string("/dev/user").unwrap_or_default();
    ["/shr/gpu.".to_string() + user.trim(), "/shr/gpu".to_string()]
        .iter()
        .any(|d| std::fs::read_dir(d).is_ok_and(|mut e| e.next().is_some()))
}

/// wgpu's futures on native backends are ready when first polled
fn now<F: Future>(f: F) -> F::Output {
    let mut f = std::pin::pin!(f);
    let mut cx = Context::from_waker(Waker::noop());
    loop {
        if let Poll::Ready(r) = f.as_mut().poll(&mut cx) {
            return r;
        }
        std::thread::yield_now();
    }
}

/// vello's texture: storage for its compute shaders, the blit's source
fn target(device: &wgpu::Device, w: u32, h: u32) -> (wgpu::Texture, wgpu::TextureView) {
    let t = device.create_texture(&wgpu::TextureDescriptor {
        label: Some("ui target"),
        size: wgpu::Extent3d { width: w, height: h, depth_or_array_layers: 1 },
        mip_level_count: 1,
        sample_count: 1,
        dimension: wgpu::TextureDimension::D2,
        usage: wgpu::TextureUsages::STORAGE_BINDING
            | wgpu::TextureUsages::TEXTURE_BINDING
            | wgpu::TextureUsages::COPY_DST
            | wgpu::TextureUsages::COPY_SRC
            | wgpu::TextureUsages::RENDER_ATTACHMENT,
        format: wgpu::TextureFormat::Rgba8Unorm,
        view_formats: &[],
    });
    let v = t.create_view(&wgpu::TextureViewDescriptor::default());
    (t, v)
}

/// what Shared is made of: made in a thread of its own (early) while ui's
/// first window, its widgets and fonts are made (on venus ~150 ms)
pub struct Parts {
    instance: wgpu::Instance,
    adapter: wgpu::Adapter,
    device: wgpu::Device,
    queue: wgpu::Queue,
    cache: Option<(wgpu::PipelineCache, std::path::PathBuf, Option<Vec<u8>>)>,
    lost: Arc<std::sync::atomic::AtomicBool>,
}

fn instance() -> wgpu::Instance {
    let i = wgpu::Instance::new(&wgpu::InstanceDescriptor { backends: wgpu::Backends::VULKAN, ..Default::default() });
    crate::mark("gpu: instance");
    i
}

/// the adapter (one that can present to surface, if there is one), the
/// message when there is none
fn adapter(instance: &wgpu::Instance, surface: Option<&wgpu::Surface<'static>>) -> Result<wgpu::Adapter, String> {
    let a = now(instance.request_adapter(&wgpu::RequestAdapterOptions {
        power_preference: wgpu::PowerPreference::default(),
        force_fallback_adapter: false,
        compatible_surface: surface,
    }))
    .map_err(|e| {
        // what Vulkan has, for the message: none, or none that can present here
        let all: Vec<String> = now(instance.enumerate_adapters(wgpu::Backends::VULKAN))
            .iter()
            .map(|a| a.get_info().name)
            .collect();
        format!("adapter: {e}; Vulkan's adapters: {all:?}")
    })?;
    crate::mark("gpu: adapter");
    Ok(a)
}

/// the parts of a Shared before there is a window: the adapter the first
/// window's surface is checked against (Gpu::new)
pub fn early() -> Result<Parts, String> {
    let i = instance();
    let a = adapter(&i, None)?;
    Parts::new(i, a)
}

impl Parts {
    /// adapter's device and queue, vello's pipeline cache
    fn new(instance: wgpu::Instance, adapter: wgpu::Adapter) -> Result<Parts, String> {
        let features = adapter.features() & (wgpu::Features::CLEAR_TEXTURE | wgpu::Features::PIPELINE_CACHE);
        let (device, queue) = now(adapter.request_device(&wgpu::DeviceDescriptor {
            label: Some("ui"),
            required_features: features,
            required_limits: wgpu::Limits::default(),
            // small blocks that grow: the default (Performance) takes 128 MB
            // and 64 MB at once and 256 MB for vello's buffers, all of it
            // memory the driver clears first (~1 ms a MB on a Broadwell:
            // half of ui's start, 2026-12-26), for one window's few textures
            memory_hints: wgpu::MemoryHints::MemoryUsage,
            ..Default::default()
        }))
        .map_err(|e| format!("device: {e}"))?;
        crate::mark("gpu: device");
        // the driver gone (gpu(4): killed, started again): wgpu says the device is lost
        let lost = Arc::new(std::sync::atomic::AtomicBool::new(false));
        let l = lost.clone();
        device.set_device_lost_callback(move |_, msg| {
            eprintln!("ui: the GPU device lost: {msg}");
            l.store(true, std::sync::atomic::Ordering::Relaxed);
        });
        // wgpu's errors are fatal (its default) but those of a lost device and
        // its memory gone (venus with a dead renderer fails allocations as out
        // of memory, before the device-lost callback): the painters are made
        // anew instead, on the processor if the GPU cannot
        let l = lost.clone();
        device.on_uncaptured_error(Arc::new(move |e: wgpu::Error| {
            let msg = e.to_string();
            let oom = matches!(e, wgpu::Error::OutOfMemory { .. });
            if oom || l.load(std::sync::atomic::Ordering::Relaxed) || msg.to_lowercase().contains("lost") {
                l.store(true, std::sync::atomic::Ordering::Relaxed);
                eprintln!("ui: wgpu, the device lost: {msg}");
                return;
            }
            panic!("wgpu error: {msg}");
        }));
        // vello's pipelines from the data of the starts before (fallback: data
        // that is not this driver's, or damaged, is ignored: an empty cache)
        let cache = if device.features().contains(wgpu::Features::PIPELINE_CACHE) {
            cachepath(&adapter.get_info()).map(|path| {
                let data = std::fs::read(&path).ok();
                let c = unsafe {
                    device.create_pipeline_cache(&wgpu::PipelineCacheDescriptor { label: Some("ui"), data: data.as_deref(), fallback: true })
                };
                crate::mark(if data.is_some() { "gpu: pipeline cache read" } else { "gpu: pipeline cache new" });
                (c, path, data)
            })
        } else {
            None
        };
        Ok(Parts { instance, adapter, device, queue, cache, lost })
    }
}

impl Shared {
    /// the device lost: no window draws with it any more
    pub fn lost(&self) -> bool {
        self.lost.load(std::sync::atomic::Ordering::Relaxed)
    }

    pub fn from(p: Parts) -> Shared {
        masonry_imaging::vello::set_pipeline_cache(p.cache.as_ref().map(|c| c.0.clone()));
        let name = p.adapter.get_info().name;
        Shared {
            instance: p.instance,
            adapter: p.adapter,
            device: p.device,
            queue: p.queue,
            renderer: RefCell::new(Renderer::new()),
            blitters: RefCell::new(Vec::new()),
            name,
            cache: RefCell::new(p.cache),
            saved: Cell::new(false),
            lost: p.lost,
        }
    }

    /// the blit from vello's texture onto a surface of format f (made once a format)
    fn blit(&self, f: wgpu::TextureFormat, enc: &mut wgpu::CommandEncoder, from: &wgpu::TextureView, to: &wgpu::TextureView) {
        let mut b = self.blitters.borrow_mut();
        if !b.iter().any(|(g, _)| *g == f) {
            b.push((f, TextureBlitter::new(&self.device, f)));
        }
        let (_, t) = b.iter().find(|(g, _)| *g == f).unwrap();
        t.copy(&self.device, enc, from, to);
    }
}

impl Gpu {
    /// the window's surface on the device of shared (the other windows'),
    /// else on one of its own: an adapter that can present to it; an error
    /// (no GPU, no Vulkan driver) leaves the window to the processor
    pub fn new(window: Arc<Window>, shared: Option<Rc<Shared>>) -> Result<Gpu, String> {
        let size = window.inner_size();
        let shared = shared.filter(|s| !s.lost());
        let (shared, surface) = match shared {
            Some(sh) => {
                let surface = sh.instance.create_surface(window.clone()).map_err(|e| format!("surface: {e}"))?;
                crate::mark("gpu: surface (the device shared)");
                if sh.adapter.is_surface_supported(&surface) {
                    (sh, surface)
                } else {
                    drop(surface);
                    return Gpu::new(window, None);
                }
            }
            None => {
                let instance = instance();
                let surface = instance.create_surface(window).map_err(|e| format!("surface: {e}"))?;
                crate::mark("gpu: surface");
                let a = adapter(&instance, Some(&surface))?;
                let sh = Shared::from(Parts::new(instance, a)?);
                (Rc::new(sh), surface)
            }
        };
        let caps = surface.get_capabilities(&shared.adapter);
        let format = caps
            .formats
            .iter()
            .copied()
            .find(|f| matches!(f, wgpu::TextureFormat::Rgba8Unorm | wgpu::TextureFormat::Bgra8Unorm))
            .ok_or("no 8-bit unorm surface format")?;
        // the window is opaque: its pixels as they are
        let alpha_mode = if caps.alpha_modes.contains(&wgpu::CompositeAlphaMode::Opaque) {
            wgpu::CompositeAlphaMode::Opaque
        } else {
            wgpu::CompositeAlphaMode::Auto
        };
        let config = wgpu::SurfaceConfiguration {
            usage: wgpu::TextureUsages::RENDER_ATTACHMENT,
            format,
            width: size.width.max(1),
            height: size.height.max(1),
            present_mode: wgpu::PresentMode::AutoVsync,
            desired_maximum_frame_latency: 2,
            alpha_mode,
            view_formats: vec![],
        };
        surface.configure(&shared.device, &config);
        crate::mark("gpu: swapchain");
        let (target, view) = target(&shared.device, config.width, config.height);
        let name = shared.name.clone();
        Ok(Gpu { surface, config, target, view, part: None, name, shared })
    }

    /// the device all windows on the GPU share, for the next window
    pub fn shared(&self) -> Rc<Shared> {
        self.shared.clone()
    }

    /// the device is lost: this Gpu draws no more
    pub fn lost(&self) -> bool {
        self.shared.lost()
    }

    fn resize(&mut self, w: u32, h: u32) {
        self.config.width = w;
        self.config.height = h;
        self.surface.configure(&self.shared.device, &self.config);
        (self.target, self.view) = target(&self.shared.device, w, h);
        self.part = None;
    }

    /// the frame w x h into the window: all of it, or only part (x y w h:
    /// what changed), drawn alone and copied into the picture kept (target)
    pub fn render(&mut self, frame: PreparedFrame<'_>, w: u32, h: u32, part: Option<(u32, u32, u32, u32)>) -> Result<(), String> {
        let mut part = part;
        if (w, h) != (self.config.width, self.config.height) {
            self.resize(w, h);
            part = None; // a new target: all of it
        }
        let tex = match self.surface.get_current_texture() {
            Ok(t) => t,
            Err(wgpu::SurfaceError::Outdated | wgpu::SurfaceError::Lost) => {
                self.resize(w, h);
                self.surface.get_current_texture().map_err(|e| format!("surface: {e}"))?
            }
            Err(e) => return Err(format!("surface: {e}")),
        };
        let sh = &*self.shared;
        let mut renderer = sh.renderer.borrow_mut();
        let mut enc = sh.device.create_command_encoder(&wgpu::CommandEncoderDescriptor { label: Some("ui blit") });
        match part {
            None => renderer
                .render_to_texture(
                    RenderTarget {
                        adapter: &sh.adapter,
                        device: &sh.device,
                        queue: &sh.queue,
                        texture: &self.target,
                        view: &self.view,
                    },
                    frame,
                )
                .map_err(|e| format!("vello: {e}"))?,
            Some(p) => {
                // the part alone (vello's work as big as it), then into the
                // picture kept; a size that repeats: its texture kept (grow)
                let (x, y, pw, ph) = crate::grow(p, self.part.as_ref().map(|(w, h, _, _)| (*w, *h)), w, h);
                part = Some((x, y, pw, ph));
                if !matches!(&self.part, Some((cw, ch, _, _)) if (*cw, *ch) == (pw, ph)) {
                    let (t, v) = target(&sh.device, pw, ph);
                    self.part = Some((pw, ph, t, v));
                }
                let (_, _, pt, pv) = self.part.as_ref().unwrap();
                renderer
                    .render_to_texture(
                        RenderTarget { adapter: &sh.adapter, device: &sh.device, queue: &sh.queue, texture: pt, view: pv },
                        frame.region(x, y, pw, ph),
                    )
                    .map_err(|e| format!("vello: {e}"))?;
                enc.copy_texture_to_texture(
                    pt.as_image_copy(),
                    wgpu::TexelCopyTextureInfo {
                        texture: &self.target,
                        mip_level: 0,
                        origin: wgpu::Origin3d { x, y, z: 0 },
                        aspect: wgpu::TextureAspect::All,
                    },
                    wgpu::Extent3d { width: pw, height: ph, depth_or_array_layers: 1 },
                );
            }
        }
        let out = tex.texture.create_view(&wgpu::TextureViewDescriptor::default());
        drop(renderer);
        sh.blit(self.config.format, &mut enc, &self.view, &out);
        sh.queue.submit([enc.finish()]);
        // the damage of this present (VK_KHR_incremental_present through
        // wgpu's present_with_damage, wsys composing only that): what changed
        // since the last present is the part drawn now, as the image presented
        // holds the whole picture (the blit above copies all of target into
        // whichever of the swapchain's images it is). Blitting only the part
        // would leave the rest of that image as it was frames ago: the damage
        // then had to be the union since that image was presented. All of it
        // (a new target, a resize, the first frame): no rects.
        let damage = part.map(|(x, y, w, h)| wgpu::Rect { x, y, w, h });
        sh.queue.present_with_damage(tex, damage.as_slice());
        // the first frame's pipelines into the cache's file, once
        if !sh.saved.get() {
            sh.saved.set(true);
            if let Some((c, p, read)) = sh.cache.borrow_mut().as_mut() {
                savecache(c.clone(), p.clone(), read.take());
            }
        }
        Ok(())
    }
}

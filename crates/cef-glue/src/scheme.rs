//! CEF `SchemeHandlerFactory` and `ResourceHandler` for `kestrel://` internal pages and IPC.

use crate::shell::ActionSink;
use cef::{
    rc::Rc, register_scheme_handler_factory, wrap_resource_handler, wrap_scheme_handler_factory,
    Browser, Callback, CefString, Frame, ImplCallback, ImplFrame, ImplPostData,
    ImplPostDataElement, ImplRequest, ImplRequestContext, ImplResourceHandler, ImplResponse,
    ImplSchemeHandlerFactory, PostDataElement, Request, RequestContext, ResourceHandler,
    ResourceReadCallback, ResourceSkipCallback, Response, SchemeHandlerFactory,
    WrapResourceHandler, WrapSchemeHandlerFactory,
};
use kestrel_core::{TabId, WindowId};
use kestrel_pages::{render_internal_page, PageResponse, INTERNAL_CSP};
use kestrel_ui::ShellAction;
use serde::Deserialize;
use std::sync::{Arc, Mutex};
use url::Url;

#[derive(Debug, Deserialize)]
#[serde(tag = "type", rename_all = "snake_case")]
enum ChromeIpcAction {
    Back { window_id: u64 },
    Forward { window_id: u64 },
    Reload { window_id: u64 },
    Home { window_id: u64 },
    NewTab { window_id: u64 },
    ToggleTheme { window_id: u64 },
    ActivateTab { tab_id: u64 },
    CloseTab { tab_id: u64 },
    OmniboxSubmit { window_id: u64, input: String },
}

impl From<ChromeIpcAction> for ShellAction {
    fn from(a: ChromeIpcAction) -> Self {
        match a {
            ChromeIpcAction::Back { window_id } => Self::Back(WindowId(window_id)),
            ChromeIpcAction::Forward { window_id } => Self::Forward(WindowId(window_id)),
            ChromeIpcAction::Reload { window_id } => Self::Reload(WindowId(window_id)),
            ChromeIpcAction::Home { window_id } => Self::Home(WindowId(window_id)),
            ChromeIpcAction::NewTab { window_id } => Self::NewTab(WindowId(window_id)),
            ChromeIpcAction::ToggleTheme { window_id } => Self::ToggleTheme(WindowId(window_id)),
            ChromeIpcAction::ActivateTab { tab_id } => Self::ActivateTab(TabId(tab_id)),
            ChromeIpcAction::CloseTab { tab_id } => Self::CloseTab(TabId(tab_id)),
            ChromeIpcAction::OmniboxSubmit { window_id, input } => Self::OmniboxSubmit {
                window: WindowId(window_id),
                input,
            },
        }
    }
}

struct ResourceState {
    page: PageResponse,
    offset: usize,
}

wrap_resource_handler! {
    struct KestrelResourceHandler {
        state: Arc<Mutex<ResourceState>>,
    }

    impl ResourceHandler {
        fn open(
            &self,
            _request: Option<&mut Request>,
            handle_request: Option<&mut i32>,
            _callback: Option<&mut Callback>,
        ) -> i32 {
            if let Some(h) = handle_request {
                *h = 1;
            }
            1
        }

        fn process_request(
            &self,
            _request: Option<&mut Request>,
            callback: Option<&mut Callback>,
        ) -> i32 {
            if let Some(cb) = callback {
                cb.cont();
            }
            1
        }

        fn response_headers(
            &self,
            response: Option<&mut Response>,
            response_length: Option<&mut i64>,
            _redirect_url: Option<&mut CefString>,
        ) {
            let Ok(guard) = self.state.lock() else {
                return;
            };
            if let Some(resp) = response {
                let mime = CefString::from(guard.page.mime_type);
                resp.set_mime_type(Some(&mime));
                resp.set_status(i32::from(guard.page.status));
                let csp_name = CefString::from("Content-Security-Policy");
                let csp_val = CefString::from(guard.page.csp);
                resp.set_header_by_name(Some(&csp_name), Some(&csp_val), 1);
            }
            if let Some(len) = response_length {
                *len = guard.page.body.len() as i64;
            }
        }

        fn skip(
            &self,
            bytes_to_skip: i64,
            bytes_skipped: Option<&mut i64>,
            _callback: Option<&mut ResourceSkipCallback>,
        ) -> i32 {
            if let Ok(mut guard) = self.state.lock() {
                let remaining = guard.page.body.len().saturating_sub(guard.offset);
                let skip = (bytes_to_skip.max(0) as usize).min(remaining);
                guard.offset += skip;
                if let Some(out) = bytes_skipped {
                    *out = skip as i64;
                }
            }
            1
        }

        fn read(
            &self,
            data_out: *mut u8,
            bytes_to_read: i32,
            bytes_read: Option<&mut i32>,
            _callback: Option<&mut ResourceReadCallback>,
        ) -> i32 {
            if data_out.is_null() || bytes_to_read <= 0 {
                if let Some(out) = bytes_read {
                    *out = 0;
                }
                return 0;
            }
            let Ok(mut guard) = self.state.lock() else {
                return 0;
            };
            let remaining = guard.page.body.len().saturating_sub(guard.offset);
            if remaining == 0 {
                if let Some(out) = bytes_read {
                    *out = 0;
                }
                return 0;
            }
            let to_copy = (bytes_to_read as usize).min(remaining);
            let src = &guard.page.body[guard.offset..guard.offset + to_copy];
            // SAFETY: CEF guarantees `data_out` is valid for at least `bytes_to_read` bytes,
            // and `to_copy <= bytes_to_read`.
            unsafe {
                std::ptr::copy_nonoverlapping(src.as_ptr(), data_out, to_copy);
            }
            guard.offset += to_copy;
            if let Some(out) = bytes_read {
                *out = to_copy as i32;
            }
            1
        }

        fn read_response(
            &self,
            data_out: *mut u8,
            bytes_to_read: i32,
            bytes_read: Option<&mut i32>,
            callback: Option<&mut Callback>,
        ) -> i32 {
            let _ = callback;
            self.read(data_out, bytes_to_read, bytes_read, None)
        }
    }
}

fn read_post_body(request: &Request) -> Option<Vec<u8>> {
    let post_data = request.post_data()?;
    let mut elements: Vec<Option<PostDataElement>> = Vec::new();
    post_data.elements(Some(&mut elements));
    let mut body = Vec::new();
    for el in elements.into_iter().flatten() {
        let count = el.bytes_count();
        if count > 0 && count <= 64 * 1024 {
            let mut buf = vec![0u8; count];
            let read = el.bytes(count, buf.as_mut_ptr());
            buf.truncate(read);
            body.extend_from_slice(&buf);
        }
    }
    Some(body)
}

wrap_scheme_handler_factory! {
    struct KestrelSchemeHandlerFactory {
        action_sink: ActionSink,
    }

    impl SchemeHandlerFactory {
        fn create(
            &self,
            _browser: Option<&mut Browser>,
            frame: Option<&mut Frame>,
            _scheme_name: Option<&CefString>,
            request: Option<&mut Request>,
        ) -> Option<ResourceHandler> {
            let req = request?;
            let req_url = CefString::from(&req.url()).to_string();
            let host = Url::parse(&req_url)
                .ok()
                .and_then(|u| u.host_str().map(str::to_string))
                .unwrap_or_else(|| "newtab".to_string());

            if host == "ipc" {
                let caller_url = frame
                    .map(|f| CefString::from(&f.url()).to_string())
                    .unwrap_or_default();
                let is_chrome_caller = caller_url.starts_with("kestrel://chrome");
                if !is_chrome_caller {
                    tracing::warn!(caller = %caller_url, "Denied kestrel://ipc from untrusted origin");
                    let page = PageResponse {
                        status: 403,
                        mime_type: "application/json",
                        csp: INTERNAL_CSP,
                        body: br#"{"error":"forbidden"}"#.to_vec(),
                    };
                    return Some(KestrelResourceHandler::new(Arc::new(Mutex::new(
                        ResourceState { page, offset: 0 },
                    ))));
                }
                if let Some(body) = read_post_body(req) {
                    match serde_json::from_slice::<ChromeIpcAction>(&body) {
                        Ok(action) => {
                            tracing::debug!(?action, "Dispatching chrome IPC action");
                            (self.action_sink)(action.into());
                        }
                        Err(e) => {
                            tracing::warn!(error = %e, "Invalid chrome IPC payload");
                        }
                    }
                }
                let page = PageResponse {
                    status: 200,
                    mime_type: "application/json",
                    csp: INTERNAL_CSP,
                    body: br#"{"ok":true}"#.to_vec(),
                };
                return Some(KestrelResourceHandler::new(Arc::new(Mutex::new(
                    ResourceState { page, offset: 0 },
                ))));
            }

            let page = render_internal_page(&host);
            Some(KestrelResourceHandler::new(Arc::new(Mutex::new(
                ResourceState { page, offset: 0 },
            ))))
        }
    }
}

/// Registers the `kestrel://` custom scheme handler factory with CEF.
pub fn register_internal_scheme_handler(action_sink: ActionSink) {
    let scheme = CefString::from("kestrel");
    let mut factory = KestrelSchemeHandlerFactory::new(action_sink);
    let ok = register_scheme_handler_factory(Some(&scheme), None, Some(&mut factory));
    tracing::info!(
        registered = ok == 1,
        "Registered kestrel:// scheme handler factory"
    );
}

/// Registers the `kestrel://` custom scheme handler factory on a profile's [`RequestContext`].
pub fn register_scheme_on_context(ctx: &RequestContext, action_sink: ActionSink) {
    let scheme = CefString::from("kestrel");
    let mut factory = KestrelSchemeHandlerFactory::new(action_sink);
    let ok = ctx.register_scheme_handler_factory(Some(&scheme), None, Some(&mut factory));
    tracing::debug!(
        registered = ok == 1,
        "Registered kestrel:// on profile RequestContext"
    );
}

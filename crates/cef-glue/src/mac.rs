//! macOS-specific CEF integration: `NSApplication` subclass implementing `CefAppProtocol`
//! and framework/sandbox loading.

use cef::application_mac::{CefAppProtocol, CrAppControlProtocol, CrAppProtocol};
use objc2::{
    define_class, msg_send, rc::Retained, runtime::Bool, ClassType, DefinedClass, MainThreadOnly,
};
use objc2_app_kit::{NSApplication, NSEvent};
use objc2_foundation::MainThreadMarker;
use std::cell::Cell;

#[derive(Default)]
pub(crate) struct KestrelAppIvars {
    handling_send_event: Cell<bool>,
}

define_class!(
    // SAFETY: `KestrelApplication` subclasses `NSApplication` on the main thread
    // and implements `CefAppProtocol` as required by CEF on macOS.
    #[unsafe(super(NSApplication))]
    #[thread_kind = MainThreadOnly]
    #[ivars = KestrelAppIvars]
    pub(crate) struct KestrelApplication;

    impl KestrelApplication {
        #[unsafe(method(sendEvent:))]
        fn send_event(&self, event: &NSEvent) {
            let was_handling = self.ivars().handling_send_event.replace(true);
            // SAFETY: Forwarding `sendEvent:` to `NSApplication` superclass on the main thread.
            let _: () = unsafe { msg_send![super(self), sendEvent: event] };
            self.ivars().handling_send_event.set(was_handling);
        }
    }

    unsafe impl CrAppProtocol for KestrelApplication {
        #[unsafe(method(isHandlingSendEvent))]
        unsafe fn is_handling_send_event(&self) -> Bool {
            Bool::new(self.ivars().handling_send_event.get())
        }
    }

    unsafe impl CrAppControlProtocol for KestrelApplication {
        #[unsafe(method(setHandlingSendEvent:))]
        unsafe fn set_handling_send_event(&self, handling_send_event: Bool) {
            self.ivars()
                .handling_send_event
                .set(handling_send_event.as_bool());
        }
    }

    unsafe impl CefAppProtocol for KestrelApplication {}
);

/// Initializes the macOS `NSApplication` singleton as `KestrelApplication`
/// so CEF's `CrAppProtocol` / `CefAppProtocol` checks succeed.
pub fn init_ns_application() {
    let _mtm =
        MainThreadMarker::new().expect("KestrelApplication must be initialized on the main thread");
    // SAFETY: `sharedApplication` is safe to call on the main thread on our `NSApplication` subclass.
    let _app: Retained<KestrelApplication> =
        unsafe { msg_send![KestrelApplication::class(), sharedApplication] };
}

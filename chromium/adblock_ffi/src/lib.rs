use adblock::lists::{FilterSet, ParseOptions};
use adblock::request::Request;
use adblock::Engine;
use std::ffi::{CStr, CString};
use std::os::raw::c_char;
use std::slice;
use std::sync::Mutex;

pub struct LumenAdblockRustEngine {
    engine: Mutex<Engine>,
}

unsafe fn cstr_to_str<'a>(ptr: *const c_char) -> &'a str {
    if ptr.is_null() {
        return "";
    }
    CStr::from_ptr(ptr).to_str().unwrap_or("")
}

fn to_cstring_ptr(s: &str) -> *mut c_char {
    CString::new(s)
        .map(|c| c.into_raw())
        .unwrap_or(std::ptr::null_mut())
}

#[no_mangle]
pub unsafe extern "C" fn lumen_adblock_engine_create(
    rules_utf8: *const c_char,
    len: usize,
) -> *mut LumenAdblockRustEngine {
    let rules_slice = if rules_utf8.is_null() || len == 0 {
        ""
    } else {
        let bytes = slice::from_raw_parts(rules_utf8 as *const u8, len);
        std::str::from_utf8(bytes).unwrap_or("")
    };

    let mut filter_set = FilterSet::new(false);
    filter_set.add_filter_list(rules_slice.to_string(), ParseOptions::default());
    let engine = Engine::new_with_filter_set(filter_set);
    Box::into_raw(Box::new(LumenAdblockRustEngine {
        engine: Mutex::new(engine),
    }))
}

#[no_mangle]
pub unsafe extern "C" fn lumen_adblock_engine_deserialize(
    data: *const u8,
    len: usize,
) -> *mut LumenAdblockRustEngine {
    if data.is_null() || len == 0 {
        return std::ptr::null_mut();
    }
    let bytes = slice::from_raw_parts(data, len);
    let mut engine = Engine::default();
    if engine.deserialize(bytes).is_err() {
        return std::ptr::null_mut();
    }
    Box::into_raw(Box::new(LumenAdblockRustEngine {
        engine: Mutex::new(engine),
    }))
}

#[no_mangle]
pub unsafe extern "C" fn lumen_adblock_engine_serialize(
    engine: *const LumenAdblockRustEngine,
    out_len: *mut usize,
) -> *mut u8 {
    if engine.is_null() || out_len.is_null() {
        return std::ptr::null_mut();
    }
    let Ok(guard) = (*engine).engine.lock() else {
        *out_len = 0;
        return std::ptr::null_mut();
    };
    let mut vec = guard.serialize();
    vec.shrink_to_fit();
    let ptr = vec.as_mut_ptr();
    *out_len = vec.len();
    std::mem::forget(vec);
    ptr
}

#[no_mangle]
pub unsafe extern "C" fn lumen_adblock_engine_destroy(engine: *mut LumenAdblockRustEngine) {
    if !engine.is_null() {
        drop(Box::from_raw(engine));
    }
}

#[no_mangle]
pub unsafe extern "C" fn lumen_adblock_check_network(
    engine: *const LumenAdblockRustEngine,
    url: *const c_char,
    source_url: *const c_char,
    resource_type: *const c_char,
    out_redirect: *mut *mut c_char,
    out_exception: *mut *mut c_char,
) -> bool {
    if !out_redirect.is_null() {
        *out_redirect = std::ptr::null_mut();
    }
    if !out_exception.is_null() {
        *out_exception = std::ptr::null_mut();
    }
    if engine.is_null() {
        return false;
    }

    let url_str = cstr_to_str(url);
    let source_str = cstr_to_str(source_url);
    let rtype_str = cstr_to_str(resource_type);

    let Ok(req) = Request::new(url_str, source_str, rtype_str, "") else {
        return false;
    };
    let Ok(guard) = (*engine).engine.lock() else {
        return false;
    };
    let result = guard.check_network_request(&req);
    if !out_redirect.is_null() {
        if let Some(ref redir) = result.redirect {
            *out_redirect = to_cstring_ptr(redir);
        }
    }
    if !out_exception.is_null() {
        if result.exception.is_some() {
            *out_exception = to_cstring_ptr("exception");
        }
    }
    result.filter.is_some()
}

#[no_mangle]
pub unsafe extern "C" fn lumen_adblock_cosmetic_resources(
    engine: *const LumenAdblockRustEngine,
    url: *const c_char,
) -> *mut c_char {
    if engine.is_null() {
        return std::ptr::null_mut();
    }
    let url_str = cstr_to_str(url);
    let Ok(guard) = (*engine).engine.lock() else {
        return std::ptr::null_mut();
    };
    let res = guard.url_cosmetic_resources(url_str);
    let json = serde_json::json!({
        "hide_selectors": res.hide_selectors,
        "injected_script": res.injected_script,
        "generichide": res.generichide,
    });
    to_cstring_ptr(&json.to_string())
}

#[no_mangle]
pub unsafe extern "C" fn lumen_adblock_free_string(s: *mut c_char) {
    if !s.is_null() {
        drop(CString::from_raw(s));
    }
}

#[no_mangle]
pub unsafe extern "C" fn lumen_adblock_free_bytes(data: *mut u8, len: usize) {
    if !data.is_null() && len > 0 {
        drop(Vec::from_raw_parts(data, len, len));
    }
}

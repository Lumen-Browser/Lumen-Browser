# Kestrel Privileged IPC Reference (`kestrel://`)

All privileged IPC messages use JSON `{ "id": u64, "method": string, "params": object }` -> `{ "id": u64, "result"?: any, "error"?: { "code": i32, "message": string } }`.

## Security Rules
- Only `kestrel://` origins are allowlisted. `http://`, `https://`, `file://`, and `about:` origins are unconditionally rejected.
- Maximum request payload size: `65536` bytes.
- Rate limit: `120` requests per 10-second window per origin.
- Every method validates parameters via typed `serde` structs.

## Methods

| Method | Allowlisted Origins | Params | Result |
|---|---|---|---|
| `version.info` | `kestrel://version`, `kestrel://newtab` | `{}` | `{ name, version, cef_version, chromium_milestone }` |
| `settings.get` | `kestrel://settings`, `kestrel://newtab` | `{ key: string }` | `{ key, value }` |
| `settings.set` | `kestrel://settings` | `{ key: string, value: JsonValue }` | `{ ok: true }` |
| `newtab.top_sites` | `kestrel://newtab` | `{}` | `{ sites: [{ title, url }] }` |

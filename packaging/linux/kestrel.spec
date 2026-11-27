Name:           kestrel-browser
Version:        @VERSION@
Release:        1%{?dist}
Summary:        Kestrel Browser (Rust + Direct Chromium Embedder)
License:        MIT OR Apache-2.0
URL:            https://kestrelbrowser.org

%description
Fast, privacy-focused desktop web browser built in Rust on Chromium.

%install
mkdir -p %{buildroot}/opt/kestrel %{buildroot}/usr/bin
cp -a dist/* %{buildroot}/opt/kestrel/
ln -s /opt/kestrel/kestrel %{buildroot}/usr/bin/kestrel
chmod 4755 %{buildroot}/opt/kestrel/chrome-sandbox || true

%files
/opt/kestrel
/usr/bin/kestrel

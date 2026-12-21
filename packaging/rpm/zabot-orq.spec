Name:           zabot-orq
Version:        0.6.4
Release:        1%{?dist}
Summary:        Zabot enterprise programming orchestrator daemon and CLI
License:        Proprietary
URL:            https://github.com/AlexandreZanata/Zabot

Requires:       bubblewrap, git, sqlite-libs, openssl-libs

%description
Headless daemon (zabotd), CLI/ACP/MCP bridge (zabotctl), and kernel-hardening
sandbox wrapper (zabot-sandbox) orchestrating native ACP agents.

%install
mkdir -p %{buildroot}/opt/zabot-orq/bin \
         %{buildroot}/usr/bin \
         %{buildroot}/usr/lib/systemd/user \
         %{buildroot}/etc/zabot-orq/policy.d \
         %{buildroot}/usr/share/zabot-orq/benchmarks
install -m 0755 %{_builddir}/zabotd %{buildroot}/opt/zabot-orq/bin/zabotd
install -m 0755 %{_builddir}/zabotctl %{buildroot}/opt/zabot-orq/bin/zabotctl
install -m 0755 %{_builddir}/zabot-sandbox %{buildroot}/opt/zabot-orq/bin/zabot-sandbox
ln -s /opt/zabot-orq/bin/zabotd %{buildroot}/usr/bin/zabotd
ln -s /opt/zabot-orq/bin/zabotctl %{buildroot}/usr/bin/zabotctl
ln -s /opt/zabot-orq/bin/zabot-sandbox %{buildroot}/usr/bin/zabot-sandbox
install -m 0644 %{_sourcedir}/packaging/systemd/*.service %{buildroot}/usr/lib/systemd/user/
install -m 0644 %{_sourcedir}/packaging/systemd/*.socket %{buildroot}/usr/lib/systemd/user/
install -m 0644 %{_sourcedir}/packaging/systemd/*.slice %{buildroot}/usr/lib/systemd/user/
install -m 0644 %{_sourcedir}/docs/benchmarks/model-catalog.json %{buildroot}/usr/share/zabot-orq/benchmarks/model-catalog.json

%preun
if command -v zabotctl >/dev/null 2>&1; then
    zabotctl daemon drain >/dev/null 2>&1 || true
fi

%files
/opt/zabot-orq/bin/*
/usr/bin/zabotd
/usr/bin/zabotctl
/usr/bin/zabot-sandbox
/usr/lib/systemd/user/*
/etc/zabot-orq/policy.d
/usr/share/zabot-orq/benchmarks/model-catalog.json

---
id: arq-linux
titulo: Integração Linux, empacotamento e atualização
status: vigente
atualizado: 2026-12-18
relacionados: [ADR-0001, ADR-0002, ADR-0003]
---

# Integração Linux e distribuição

## 1. Sessão gráfica

- **Wayland primeiro:** o lançador define `QT_QPA_PLATFORM="wayland;xcb"` (o `AppRun` do 0.6.x força `xcb`). Ativação de janela via xdg-activation (abrir a partir de notificação).
- **Matriz de teste:** GNOME, KDE, COSMIC e X11, com escala fracionária.
- **Área de transferência:** só a UI (no Wayland exige foco). O `zabotd` nunca toca nela.
- **Portais:** FileChooser e OpenURI via xdg-desktop-portal; `org.freedesktop.FileManager1.ShowItems` para "revelar no gerenciador de arquivos".
- **Esquema de URL:** `zabot://task/<id>` e `zabot://run/<id>`, via `x-scheme-handler` no `.desktop`, para links de notificação, CLI e editores. O OAuth continua no loopback `127.0.0.1:47821` (já existe).

## 2. systemd --user

| Unit | Papel |
|---|---|
| `zabotd.socket` | Ativação por socket em `%t/zabot-orq/core.sock`: a UI conecta e o daemon sobe |
| `zabotd.service` | `Type=notify`, `WatchdogSec=30`, `Restart=on-failure`, `Slice=zabot.slice` |
| `zabot.slice` | Limites do Zabot como um todo |
| `zabot-tasks.slice` | Escopos transitórios por tarefa (`StartTransientUnit` via D-Bus `org.freedesktop.systemd1`) com `MemoryMax`, `CPUWeight`, `TasksMax`; `systemctl --user status` mostra cada tarefa e o cgroup mata a árvore inteira |

- **Inibir suspensão:** `org.freedesktop.login1.Manager.Inhibit("sleep", …, "delay")` enquanto há tarefas rodando (configurável).
- **Fora de sessão:** `loginctl enable-linger` opcional para devbox (tarefas continuam após logout).
- **Logs:** journald com campos estruturados (veja [observabilidade](observabilidade-e-qualidade.md)).
- **Sem systemd:** a UI sobe o `zabotd` com `setsid` + `flock`; escopos e watchdog ficam desligados (degradação, P-09).

## 3. Notificações e segredos

- `org.freedesktop.Notifications` direto do `zabotd` (funciona sem UI), com ações "Abrir" e "Aprovar". Ações de alto risco abrem o app.
- Segredos via Secret Service (libsecret); `systemd-creds` em headless (veja [segurança](seguranca.md)).

## 4. Terminal

- PTY no `zabotd` (`PtyService`): sobrevive à UI e a UI só renderiza.
- O `TerminalView` ganha parser VT real com **libvterm** (MIT). Hoje ele só remove ANSI, então TUIs (vim, htop) não funcionam.
- "Abrir worktree no editor/terminal do sistema" via `Actions` (contrato existente).

## 5. Empacotamento

| Canal | Status | Notas |
|---|---|---|
| **deb + APT** | Oficial (F2) | Qt 6.8.3 embutido em `/opt/zabot-orq`, Node embutido, perfil AppArmor com `userns` para o `zabot-sandbox`, units em `/usr/lib/systemd/user`, `.desktop` com app id próprio. Build na base mais antiga suportada (Ubuntu 22.04 / Debian 12) |
| **RPM + dnf** | Oficial (F2) | Fedora/RHEL, comuns em empresa |
| **AppImage** | Experimentar | Sem perfil AppArmor: a sandbox cai para só Landlock; units vão para `~/.config/systemd/user` |
| **Flatpak** | Descartado | O orquestrador precisa de git, compiladores e node do host e de criar a própria sandbox; `flatpak-spawn --host` anularia as duas coisas |

- **Coexistência com o 0.6.x (ADR-0002):** nome de pacote, prefixo, `.desktop`, nome D-Bus, diretório de dados e origem APT **diferentes** do pacote `zabot`. O 0.6.x usa unattended-upgrades na origem `zabot`; um pacote nosso com o mesmo nome colidiria.
- **Caminho fixo a corrigir na F0:** `src/core/Bots.cpp` procura o Node em `/opt/zabot/node/bin/node` (instalação do 0.6.x). O valor passa a vir do prefixo do manifesto.

## 6. Atualização e rollback

1. **Canais:** stable e beta como suites; unattended-upgrades opcional. A política gerenciada pode fixar a versão; empresas usam espelho interno.
2. **Drenagem:** o `postinst` não reinicia daemons de usuário. O `zabotd` detecta o binário novo e:
   - para de aceitar turnos novos;
   - faz checkpoint;
   - espera os turnos terminarem, ou interrompe com retomada (`interrupted` → `auto_resume`);
   - se re-executa.
3. **Compatibilidade:** o handshake `core/hello` com major diferente mostra `UpdateRequiredOverlay.qml` (o contrato `Updates.requirement` já existe).
4. **Rollback:** falha ao subir 3 vezes (`StartLimitBurst`) leva a UI a oferecer rollback (`update-rollback.json` já existe). O repositório mantém a versão N-1. As migrações expandir/contrair deixam a N-1 ler o banco, e o backup pré-migração cobre o resto.

"""The launcher is opened only by the player. No browser, updater or background service."""
# SPDX-License-Identifier: GPL-3.0-or-later
from queue import Empty, SimpleQueue
from threading import Thread
from pathlib import Path
from secrets import token_hex

from .client import Profile, PROFILES, Unavailable

BG, BAR, BOX, WHITE, MUTED = "#080F20", "#0e1e3e", "#152b52", "#f4f9ff", "#b0c5e2"
MINT, SKY, SUN = "#36f2c1", "#62c9ff", "#ffbf62"
NAME = {"legacy": "Smash 4 Legacy", "vanilla": "Vanilla Smash 4"}
COPY = {
    "legacy": "Legacy saves and outfits  /  Melee movement and Legacy TE menus still in development",
    "vanilla": "Stock Wii U gameplay and presentation  /  No Legacy assists  /  Independent saves and settings",
}


def run_action(obj, task, path, args, poll_pads, jump_windows=None):
    """Use the captured fields for this action. Only Save persists them."""
    if task == "save":
        obj.configure(path, args[0])
        return NAME[obj.mode] + " settings saved."
    if task == "connect":
        return obj.connect(*args)
    if task == "session":
        return obj.session(*args, synthetic_pads=poll_pads)
    if task == "local":
        pilot = {"jump_windows": jump_windows} if jump_windows is not None else {}
        return obj.play_local(Path(path), **pilot) if path else "Select a WUA or title folder first."
    if task == "boot":
        return obj.boot(Path(path)) if path else "Select a WUA or title folder first."
    if task == "rollback":
        return obj.rollback()
    raise ValueError("Unknown launcher action")


def open_launcher(initial):
    import tkinter as tk
    from tkinter import filedialog
    root = tk.Tk()
    root.title("Smash 4 Legacy   /   Launcher")
    root.configure(bg=BG)
    root.geometry("830x728")
    root.minsize(760, 698)
    root.option_add("*Font", "{Segoe UI} 10")
    mode = tk.StringVar(value=initial.mode)
    game = tk.StringVar()
    local = tk.StringVar()
    peer = tk.StringVar()
    slot = tk.IntVar(value=0)
    synthetic = tk.BooleanVar(value=False)
    pilot = tk.BooleanVar(value=False)
    jump = [tk.StringVar(value="0"), tk.StringVar(value="0")]
    invite = tk.StringVar()
    status = tk.StringVar()
    events = SimpleQueue()
    actions = []
    running = False

    def label(parent, txt, color=WHITE, size=10, bold=False, **kw):
        return tk.Label(parent, text=txt, bg=parent.cget("bg"), fg=color,
                        font=("Segoe UI", size, "bold" if bold else "normal"), **kw)

    def button(parent, txt, command, *, bg=BOX, fg=WHITE, **kw):
        btn = tk.Button(parent, text=txt, command=command, bg=bg, fg=fg,
                        activeforeground=BG, activebackground=SKY, padx=14, pady=7,
                        relief="flat", bd=0, cursor="hand2", font=("Segoe UI", 10, "bold"), **kw)
        actions.append(btn)
        return btn

    def row(parent, bg=None, **kw):
        box = tk.Frame(parent, bg=bg or parent.cget("bg"))
        box.pack(fill="x", **kw)
        return box

    def field(parent, var, width=24, **kw):
        return tk.Entry(parent, textvariable=var, width=width, bg=BG, fg=WHITE, relief="flat",
                        insertbackground=WHITE, selectbackground="#17558b", highlightthickness=1,
                        highlightbackground="#315281", highlightcolor=SKY, font=("Consolas", 11), **kw)

    def selected():
        return Profile(mode.get(), initial.storage)

    def choose(which):
        if running:
            return
        mode.set(which)
        for name, btn in choices.items():
            btn.config(bg=(MINT if name == "legacy" else SKY) if name == which else BOX,
                       fg=BG if name == which else WHITE, text=("✓   " if name == which else "") + NAME[name])
        caption.config(text=COPY[which])
        pilot.set(False)
        if which == "legacy":
            options.pack(fill="x", before=card)
        else:
            options.pack_forget()
        for val in (peer, invite):
            val.set("")
        slot.set(0)
        synthetic.set(False)
        game.set("")
        local.set("51420")
        try:
            values = selected().settings()
            game.set(values.get("game", ""))
            local.set(str(values.get("port", 51420)))
            status.set(NAME[which] + " selected. Only peers using the same mode can connect.")
        except (OSError, Unavailable) as exc:
            status.set(str(exc))

    def finish():
        nonlocal running
        try:
            message = events.get_nowait()
        except Empty:
            root.after(180, finish)
            return
        running = False
        for btn in actions:
            btn.config(state="normal")
        status.set(message)

    def start(task):
        nonlocal running
        if running:
            return
        # Read all Tk variables on the UI thread. A pending check uses one profile.
        obj, path = selected(), game.get().strip()
        args = (local.get(), peer.get(), slot.get(), invite.get())
        poll_pads = synthetic.get()
        windows = (",".join(v.get() for v in jump)
                   if task == "local" and obj.mode == "legacy" and pilot.get() else None)
        def worker():
            try:
                answer = run_action(obj, task, path, args, poll_pads, windows)
            except Exception as exc:
                # Always return control to the UI, including on path resolution
                # errors in the worker. No background access to Tk widgets.
                answer = str(exc) or type(exc).__name__
            events.put(answer)
        for btn in actions:
            btn.config(state="disabled")
        running = True
        status.set(NAME[obj.mode] + "    /    " + {"connect": "Waiting for the other player…", "boot": "Checking native startup…",
                                                 "session": "Synchronizing synthetic inputs and testing a rematch…",
                                                 "local": (f"Offline landing pilot · P1,P2 = {windows}" if windows
                                                           else "Local preview · stock rules, offline only"),
                                                 "save": "Saving…", "rollback": "Testing two local peers…"}[task])
        Thread(target=worker, daemon=False).start()
        root.after(180, finish)

    def browse(folder):
        path = (filedialog.askdirectory(parent=root, title="Extracted US game folder") if folder else
                filedialog.askopenfilename(parent=root, title="Select your game", filetypes=[("Wii U archive", "*.wua")]))
        if path:
            game.set(path)

    def close():
        if running:
            status.set("A check is running. Close the launcher once it finishes.")
        else:
            root.destroy()

    top = row(root, BAR)
    label(top, "///  SMASH 4", WHITE, 17, True).pack(side="left", padx=(24, 4), pady=11)
    label(top, "LEGACY", MINT, 17, True).pack(side="left")
    label(top, "DEVELOPMENT BUILD", SUN, 9, True).pack(side="right", padx=22)
    content = tk.Frame(root, bg=BG)
    content.pack(fill="both", expand=True, padx=24, pady=12)
    line = row(content)
    label(line, "Choose your game", WHITE, 17, True).pack(side="left")
    label(line, "Legacy is the default", MINT, 10, True).pack(side="right")
    tabs = row(content, pady=8)
    choices = {}
    for index, key in enumerate(PROFILES):
        tabs.columnconfigure(index, weight=1, uniform="game")
        btn = button(tabs, NAME[key], lambda key=key: choose(key))
        btn.config(font=("Segoe UI", 14, "bold"), pady=10)
        btn.grid(row=0, column=index, sticky="ew", padx=(0, 5) if index == 0 else (5, 0))
        choices[key] = btn
    caption = label(content, "", MUTED, 10, wraplength=710, justify="left")
    caption.pack(anchor="w", pady=(0, 9))
    title = row(content)
    label(title, "Game files", WHITE, 13, True).pack(side="left")
    label(title, "One folder per profile for settings and saves", MUTED, 9).pack(side="right")
    line = row(content, pady=7)
    field(line, game).pack(side="left", fill="x", expand=True, ipady=7, padx=(0, 8))
    button(line, "Folder", lambda: browse(True)).pack(side="left")
    button(line, "WUA", lambda: browse(False)).pack(side="left", padx=6)
    button(line, "Save", lambda: start("save")).pack(side="left")
    button(line, "Play offline", lambda: start("local"), bg=MINT, fg=BG).pack(side="left", padx=(8, 0))
    options = tk.Frame(content, bg=BG)
    toggle = tk.Checkbutton(options, text="Test X after neutral air", variable=pilot,
                            bg=BG, fg=MINT, activebackground=BG, activeforeground=WHITE, selectcolor=BOX)
    toggle.pack(side="left")
    actions.append(toggle)
    for i, value in enumerate(jump, 1):
        label(options, f"P{i}", WHITE, 10, True).pack(side="left", padx=(12, 3))
        control = tk.Spinbox(options, from_=0, to=10, textvariable=value, width=3,
                             bg=BOX, fg=WHITE, buttonbackground=SKY, insertbackground=WHITE)
        control.pack(side="left")
        actions.append(control)
    label(options, "Early ticks · Luigi and Meta Knight", MUTED, 9).pack(side="left", padx=10)
    card = row(content, BAR, pady=9)
    panel = tk.Frame(card, bg=BAR)
    panel.pack(fill="x", padx=15, pady=11)
    line = row(panel)
    label(line, "Direct Connect", WHITE, 15, True).pack(side="left")
    label(line, "ROLLBACK  /  SIMULATION", SKY, 9, True).pack(side="right")
    label(panel, "Choose opposite slots and share a private invite. Both players must choose the same test.",
          MUTED, 10, wraplength=680, justify="left").pack(anchor="w", pady=(1, 5))
    line = row(panel)
    for n in (0, 1):
        opt = tk.Radiobutton(line, text="P"+str(n+1), variable=slot, value=n, fg=WHITE, bg=BAR,
                             activebackground=BAR, activeforeground=MINT, selectcolor=BG)
        opt.pack(side="left")
        actions.append(opt)
    label(line, "Local port", MUTED).pack(side="left", padx=(12, 5))
    field(line, local, width=7).pack(side="left", ipady=6)
    label(line, "Peer IPv4:port", MUTED).pack(side="left", padx=(12, 5))
    field(line, peer).pack(side="left", fill="x", expand=True, ipady=6)
    line = row(panel, pady=8)
    field(line, invite).pack(side="left", fill="x", expand=True, ipady=7, padx=(0, 7))
    button(line, "New invite", lambda: invite.set(token_hex(32))).pack(side="left")
    button(line, "Check peer", lambda: start("connect"), bg=MINT, fg=BG).pack(side="left", padx=(7, 0))
    line = row(panel)
    button(line, "Test local rollback", lambda: start("rollback")).pack(side="left")
    button(line, "Check native boot", lambda: start("boot")).pack(side="left", padx=8)
    button(line, "Run peer simulation", lambda: start("session"), bg=SKY, fg=BG).pack(side="right")
    poll = tk.Checkbutton(line, text="Poll synthetic pads", variable=synthetic, fg=WHITE, bg=BAR,
                          activebackground=BAR, activeforeground=MINT, selectcolor=BG)
    poll.pack(side="right", padx=8)
    actions.append(poll)
    label(content, "Offline profiles have separate saves. Peer tests simulate inputs.", SUN, 10, True,
          anchor="w").pack(fill="x", pady=(4, 2))
    label(content, "", MINT, 10, textvariable=status, wraplength=686, justify="left", anchor="w").pack(fill="x")
    root.protocol("WM_DELETE_WINDOW", close)
    choose(initial.mode)
    root.mainloop()

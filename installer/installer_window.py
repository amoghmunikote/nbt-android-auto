# SPDX-License-Identifier: GPL-3.0-only
"""The installer's window (nbt_aa_installer.py opens it; everything that touches the head unit is there).

Plain tkinter, no other package. tkinter has no rounded, smooth shapes, so RoundBox draws them: its corners are small
images with smoothed edges, the rest are rectangles. Work runs in a thread of its own; it talks to the window only
through a queue, which pump() empties.
"""
import json
import queue
import re
import sys
import threading
import time
import tkinter as tk
import tkinter.font as tkfont
from tkinter import filedialog

BG, CARD, FIELD, LINE = '#0f1217', '#181d24', '#10141a', '#2a313c'
TEXT, MUTED, FAINT = '#eceff4', '#9aa4b2', '#6f7a89'
ACCENT, OK, WARN, BAD = '#2f6fed', '#3ecf8e', '#f5b94a', '#ff6b6b'

# a button's look: fill, fill under the pointer, border, text
BUTTONS = {
    'primary': (ACCENT, '#4580f5', ACCENT, '#ffffff'),
    'secondary': ('#222933', '#2c3541', '#343e4b', TEXT),
    'danger': (CARD, '#33222a', '#5b333b', '#ff8f8f'),
    'link': (None, None, None, MUTED),
    'chosen': ('#1d3358', '#1d3358', ACCENT, '#ffffff'),
}


def mix(a, b, t):
    """the colour t of the way from a to b"""
    pair = zip((int(a[i:i + 2], 16) for i in (1, 3, 5)), (int(b[i:i + 2], 16) for i in (1, 3, 5)))
    return '#%02x%02x%02x' % tuple(round(x + (y - x) * t) for x, y in pair)


class RoundBox(tk.Canvas):
    """a canvas with a rounded box behind whatever is put on it"""
    corners = {}

    def __init__(self, parent, radius, fill, border=None, line=1, **options):
        self.around = parent['bg']
        super().__init__(parent, bg=self.around, highlightthickness=0, bd=0, **options)
        self.radius, self.fill, self.border, self.line = radius, fill, border or fill, line
        self.bind('<Configure>', lambda _event: self.paint(), add='+')

    def corner(self, right, bottom):
        r, key = self.radius, (self.radius, self.fill, self.border, self.line, self.around, right, bottom)
        if key not in self.corners:
            rows = []
            for y in range(r):
                row = []
                for x in range(r):
                    px, py = (x if right else r - 1 - x), (y if bottom else r - 1 - y)
                    outer = inner = 0
                    for sy in range(4):
                        for sx in range(4):
                            d = ((px + (sx + .5) / 4) ** 2 + (py + (sy + .5) / 4) ** 2) ** .5
                            outer += d <= r
                            inner += d <= r - self.line
                    row.append(mix(mix(self.around, self.border, outer / 16), self.fill, inner / 16))
                rows.append('{%s}' % ' '.join(row))
            image = tk.PhotoImage(master=self, width=r, height=r)
            image.put(' '.join(rows))
            self.corners[key] = image
        return self.corners[key]

    def paint(self, fill=None, border=None):
        self.fill, self.border = fill or self.fill, border or self.border
        w, h, r, n = self.winfo_width(), self.winfo_height(), self.radius, self.line
        self.delete('box')
        if w < 2 * r or h < 2 * r:
            return
        def bar(x0, y0, x1, y1, colour):
            if x1 > x0 and y1 > y0:
                self.create_rectangle(x0, y0, x1, y1, fill=colour, width=0, tags='box')
        bar(r, 0, w - r, h, self.border)
        bar(0, r, w, h - r, self.border)
        bar(r, n, w - r, h - n, self.fill)
        bar(n, r, w - n, h - r, self.fill)
        for right in (0, 1):
            for bottom in (0, 1):
                self.create_image(w - r if right else 0, h - r if bottom else 0, anchor='nw', tags='box',
                                  image=self.corner(right, bottom))
        self.tag_lower('box')


class Card(RoundBox):
    """a rounded box as high as the frame in it (self.body)"""

    def __init__(self, parent, ui, pad=20):
        super().__init__(parent, ui.px(12), CARD, LINE, ui.px(1), height=1)
        self.pad = ui.px(pad)
        self.body = tk.Frame(self, bg=CARD)
        item = self.create_window(self.pad, self.pad, anchor='nw', window=self.body)
        self.bind('<Configure>', lambda e: self.itemconfigure(item, width=max(1, e.width - 2 * self.pad)), add='+')
        ui.cards.append(self)

    def settle(self):
        self.body.update_idletasks()
        self.configure(height=self.body.winfo_reqheight() + 2 * self.pad)


class Button(RoundBox):
    def __init__(self, parent, ui, text, command, kind='secondary', size=10, bold=False, height=38, pad=18):
        self.font = ui.font(size, bold or kind == 'primary')
        self.kind, self.text, self.command, self.enabled, self.over = kind, text, command, True, False
        super().__init__(parent, ui.px(8), CARD, line=ui.px(1), height=ui.px(height), takefocus=1, cursor='hand2',
                         width=self.font.measure(text) + 2 * ui.px(pad))
        self.bind('<Enter>', lambda _e: self.hover(True))
        self.bind('<Leave>', lambda _e: self.hover(False))
        self.bind('<ButtonRelease-1>', lambda e: self.press()
                  if 0 <= e.x < self.winfo_width() and 0 <= e.y < self.winfo_height() else None)
        for key in ('<space>', '<Return>'):
            self.bind(key, lambda _e: self.press())
        for event in ('<FocusIn>', '<FocusOut>'):
            self.bind(event, lambda _e: self.paint())

    def hover(self, over):
        self.over = over
        self.paint()

    def press(self):
        if self.enabled:
            self.command()

    def set(self, enabled=None, kind=None, text=None):
        self.enabled = self.enabled if enabled is None else enabled
        self.kind, self.text = kind or self.kind, text or self.text
        self.configure(cursor='hand2' if self.enabled else 'arrow', takefocus=1 if self.enabled else 0)
        self.paint()

    def paint(self, fill=None, border=None):
        normal, over, edge, colour = (c or self.around for c in BUTTONS[self.kind])
        if self.kind == 'link' and self.over:
            colour = TEXT
        fill = over if self.over and self.enabled else normal
        if not self.enabled:
            fill, edge, colour = (mix(self.around, c, .4) for c in (fill, edge, colour))
        elif self.focus_get_safe():
            edge = '#8db4ff'
        super().paint(fill, edge)
        self.delete('text')
        self.create_text(self.winfo_width() // 2, self.winfo_height() // 2, text=self.text, fill=colour,
                         font=self.font, tags='text')

    def focus_get_safe(self):
        try:
            return self.focus_get() is self
        except KeyError:      # tkinter does not know a native dialog that has the focus
            return False


class Field(tk.Frame):
    """a caption and under it a text field"""

    def __init__(self, parent, ui, caption, value='', secret=False):
        super().__init__(parent, bg=parent['bg'])
        ui.label(self, caption, 9, MUTED).pack(anchor='w', pady=(0, ui.px(5)))
        self.box = RoundBox(self, ui.px(8), FIELD, LINE, ui.px(1), height=ui.px(40), width=ui.px(80))
        self.box.pack(fill='x')
        self.value = tk.StringVar(value=value)
        self.entry = tk.Entry(self.box, textvariable=self.value, show='\u2022' if secret else '', bg=FIELD, fg=TEXT,
                              disabledbackground=FIELD, disabledforeground=FAINT, insertbackground=TEXT, bd=0,
                              highlightthickness=0, font=ui.font(11), selectbackground=ACCENT, width=1)
        left, right = ui.px(12), ui.px(60) if secret else ui.px(12)
        self.entry.place(x=left, y=ui.px(4), relwidth=1, width=-left - right, height=ui.px(32))
        self.entry.bind('<FocusIn>', lambda _e: self.box.paint(border=ACCENT))
        self.entry.bind('<FocusOut>', lambda _e: self.box.paint(border=LINE))
        self.value.trace_add('write', lambda *_a: self.box.paint(border=ACCENT if self.box.border == BAD else None))
        if secret:
            self.eye = tk.Label(self.box, text='Show', bg=FIELD, fg=MUTED, font=ui.font(9), cursor='hand2')
            self.eye.place(relx=1, x=-ui.px(12), rely=.5, anchor='e')
            self.eye.bind('<Button-1>', lambda _e: self.reveal())

    def reveal(self):
        hidden = bool(self.entry['show'])
        self.entry.configure(show='' if hidden else '\u2022')
        self.eye.configure(text='Hide' if hidden else 'Show')

    def complain(self):
        self.entry.focus_set()
        self.box.after(1, lambda: self.box.paint(border=BAD))


class Progress(tk.Canvas):
    """a thin bar: a part of the whole, or a piece running along it while there is nothing to count"""

    def __init__(self, parent, ui):
        super().__init__(parent, bg=parent['bg'], height=ui.px(6), highlightthickness=0, bd=0)
        self.part, self.colour, self.step, self.timer = 0, ACCENT, 0, None
        self.bind('<Configure>', lambda _e: self.paint())

    def show(self, part, colour=ACCENT):
        """part: 0 .. 1, or None for the running piece"""
        self.part, self.colour = part, colour
        if part is None and self.timer is None:
            self.run()
        self.paint()

    def run(self):
        self.timer = None
        if self.part is None:
            self.step = (self.step + 1) % 100
            self.paint()
            self.timer = self.after(16, self.run)

    def paint(self):
        w, h = self.winfo_width(), self.winfo_height()
        self.delete('all')
        def pill(a, b, colour):
            if b - a >= h:
                self.create_line(a + h / 2, h / 2, b - h / 2, h / 2, fill=colour, width=h, capstyle='round')
        pill(0, w, '#262d37')
        if self.part is None:
            a = -.3 + 1.3 * self.step / 100
            pill(max(0, a) * w, min(1, a + .3) * w, self.colour)
        elif self.part > 0:
            pill(0, max(h, w * min(1, self.part)), self.colour)


class Window:
    def __init__(self, core, args):
        self.core, self.args, self.busy, self.messages = core, args, False, queue.Queue()
        self.fonts, self.cards, self.wrapped, self.width = {}, [], [], 0
        if sys.platform == 'win32':      # sharp on scaled displays; before the first window
            import ctypes
            try:
                ctypes.windll.shcore.SetProcessDpiAwareness(1)
            except (AttributeError, OSError):
                pass
        self.root = root = tk.Tk()
        root.withdraw()
        root.title(core.APP_NAME)
        root.configure(bg=BG)
        self.scale = max(1.0, root.winfo_fpixels('1i') / 96)
        families = set(tkfont.families(root))
        self.sans = next((f for f in ('Segoe UI', 'SF Pro Text', 'Helvetica Neue', 'Noto Sans', 'DejaVu Sans')
                          if f in families), 'TkDefaultFont')
        self.mono = next((f for f in ('Cascadia Mono', 'Consolas', 'Menlo', 'DejaVu Sans Mono') if f in families),
                         'Courier')
        self.icon = None
        try:
            self.icon = tk.PhotoImage(master=root, file=str(core.payload_dir().parent / 'icon.png'))
            root.iconphoto(True, self.icon)
        except tk.TclError:
            pass
        self.build()
        self.details(False)
        self.idle()
        root.protocol('WM_DELETE_WINDOW', self.close)
        self.place(root, None)
        root.deiconify()
        root.bind('<Configure>', self.resized)
        self.password.entry.focus_set()
        self.pump()

    # ---------------------------------------------------------------- helpers
    def px(self, n):
        return max(1, round(n * self.scale))

    def font(self, size, bold=False, mono=False):
        key = (size, bold, mono)
        if key not in self.fonts:      # in pixels, so text and boxes grow alike
            self.fonts[key] = tkfont.Font(self.root, family=self.mono if mono else self.sans,
                                          size=-round(size * 4 / 3 * self.scale), weight='bold' if bold else 'normal')
        return self.fonts[key]

    def label(self, parent, text='', size=10, colour=TEXT, bold=False, **options):
        return tk.Label(parent, text=text, bg=parent['bg'], fg=colour, font=self.font(size, bold), bd=0,
                        justify='left', anchor='w', **options)

    def wrapping(self, label):
        """the label's lines follow the window's width (layout)"""
        self.wrapped.append(label)
        return label

    def layout(self, width):
        """line breaks and card heights for a window of this width"""
        self.width = width
        for label in self.wrapped:
            label.configure(wraplength=width - 2 * self.px(24) - 2 * self.px(20))
        for card in self.cards:
            card.settle()
        self.root.update_idletasks()

    def resized(self, event):
        if event.widget is self.root and event.width != self.width:
            self.layout(event.width)

    def place(self, window, over):
        """a window in the middle of the screen or of another window, with a dark title bar"""
        window.update_idletasks()
        w, h = window.winfo_reqwidth(), window.winfo_reqheight()
        if over:
            x = over.winfo_rootx() + (over.winfo_width() - w) // 2
            y = over.winfo_rooty() + (over.winfo_height() - h) // 3
        else:
            w = self.px(680)
            self.layout(w)
            h = window.winfo_reqheight()
            window.minsize(self.px(620), min(h, self.px(480)))
            window.geometry('%dx%d' % (w, h))
            x, y = (window.winfo_screenwidth() - w) // 2, (window.winfo_screenheight() - h) // 3
        window.geometry('+%d+%d' % (max(0, x), max(0, y)))
        if sys.platform == 'win32':
            import ctypes
            try:
                handle = ctypes.windll.user32.GetParent(window.winfo_id())
                ctypes.windll.dwmapi.DwmSetWindowAttribute(handle, 20, ctypes.byref(ctypes.c_int(1)), 4)
            except (AttributeError, OSError):
                pass

    # ---------------------------------------------------------------- the window
    def build(self):
        px, core, args = self.px, self.core, self.args
        page = tk.Frame(self.root, bg=BG)
        page.pack(fill='both', expand=True, padx=px(24), pady=px(22))

        head = tk.Frame(page, bg=BG)
        head.pack(fill='x', pady=(0, px(18)))
        if self.icon:
            self.logo = self.icon.subsample(max(1, round(256 / px(52))))
            tk.Label(head, image=self.logo, bg=BG, bd=0).pack(side='left', padx=(0, px(14)))
        self.version = self.label(head, '', 9, FAINT)
        self.version.pack(side='right', anchor='n', pady=(px(8), 0))
        names = tk.Frame(head, bg=BG)
        names.pack(side='left')
        self.label(names, 'NBT Android Auto', 17, bold=True).pack(anchor='w')
        self.label(names, 'Wired Android Auto for the BMW NBT head unit', 10, MUTED).pack(anchor='w')

        # the connection
        card = Card(page, self)
        card.pack(fill='x', pady=(0, px(14)))
        body = card.body
        self.label(body, 'Connect to the car', 12, bold=True).pack(anchor='w')
        self.wrapping(self.label(body, core.tr('intro'), 10, MUTED)).pack(fill='x', pady=(px(3), px(14)))
        row = tk.Frame(body, bg=CARD)
        row.pack(fill='x')
        row.columnconfigure((0, 1), weight=1, uniform='half')
        self.host = Field(row, self, core.tr('host'), args.host)
        self.host.grid(row=0, column=0, sticky='ew', padx=(0, px(7)))
        self.password = Field(row, self, core.tr('password'), secret=True)
        self.password.grid(row=0, column=1, sticky='ew', padx=(px(7), 0))
        self.password.entry.bind('<Return>', lambda _e: self.install())
        self.more = Button(body, self, '', self.advanced, 'link', 9, height=26, pad=2)
        self.more.pack(anchor='w', pady=(px(10), 0))
        self.extra = tk.Frame(body, bg=CARD)
        self.port = Field(self.extra, self, core.tr('port'), str(args.port))
        self.user = Field(self.extra, self, core.tr('user'), args.user)
        self.port.grid(row=0, column=0, sticky='ew', padx=(0, px(14)))
        self.user.grid(row=0, column=1, sticky='ew', padx=(0, px(14)))
        slot = tk.Frame(self.extra, bg=CARD)
        slot.grid(row=0, column=2, sticky='ew')
        self.extra.columnconfigure((0, 1), weight=1, uniform='small')
        self.label(slot, core.tr('slot'), 9, MUTED).pack(anchor='w', pady=(0, px(5)))
        self.slots = {}
        for value, text in ((None, 'Automatic'), ('a', 'A'), ('b', 'B')):
            self.slots[value] = Button(slot, self, text, lambda v=value: self.choose(v), height=40)
            self.slots[value].pack(side='left', padx=(0 if value is None else px(6), 0))
        self.wrapping(self.label(self.extra, 'Automatic installs into the slot that is not running, so the version you '
                                 'have now stays as a fallback.', 9, FAINT)).grid(
            row=1, column=0, columnspan=3, sticky='ew', pady=(px(8), 0))
        self.choose(args.slot)
        self.advanced(bool(args.slot) or args.port != core.DEFAULT_PORT or args.user != 'root')

        # what to do
        row = tk.Frame(page, bg=BG)
        row.pack(fill='x', pady=(0, px(14)))
        self.go = Button(row, self, core.tr('install'), self.install, 'primary', 11, height=46, pad=26)
        self.go.pack(fill='x', pady=(0, px(10)))
        others = tk.Frame(row, bg=BG)
        others.pack(fill='x')
        others.columnconfigure((0, 1, 2), weight=1, uniform='third')
        self.reboot_button = Button(others, self, core.tr('reboot'), self.reboot)
        self.logs_button = Button(others, self, core.tr('logs'), self.logs)
        self.remove_button = Button(others, self, core.tr('uninstall'), self.uninstall, 'danger')
        for column, button in enumerate((self.reboot_button, self.logs_button, self.remove_button)):
            button.grid(row=0, column=column, sticky='ew', padx=(px(10) if column else 0, 0))
        self.buttons = [self.go, self.reboot_button, self.logs_button, self.remove_button, *self.slots.values()]

        # how it goes
        card = Card(page, self)
        card.pack(fill='x')
        body = card.body
        row = tk.Frame(body, bg=CARD)
        row.pack(fill='x')
        self.dot = RoundBox(row, px(5), FAINT, width=2 * px(5), height=2 * px(5))
        self.dot.pack(side='left', padx=(0, px(10)))
        self.title = self.label(row, '', 12, bold=True)
        self.title.pack(side='left')
        self.count = self.label(row, '', 10, MUTED)
        self.count.pack(side='right')
        self.text = self.wrapping(self.label(body, '', 10, MUTED))
        self.text.pack(fill='x', pady=(px(4), px(12)))
        self.bar = Progress(body, self)
        self.bar.pack(fill='x')
        row = tk.Frame(body, bg=CARD)
        row.pack(fill='x', pady=(px(8), 0))
        self.fold = Button(row, self, '', self.details, 'link', 9, height=26, pad=2)
        self.fold.pack(side='left')
        self.copy = Button(row, self, 'Copy log', self.copy_log, 'link', 9, height=26, pad=2)
        self.copy.pack(side='right')

        self.log_box = RoundBox(page, px(12), '#0b0e12', LINE, px(1), height=px(210))
        self.output = tk.Text(self.log_box, bg='#0b0e12', fg='#b8c1cd', font=self.font(9, mono=True), bd=0, height=1,
                              width=1, highlightthickness=0, wrap='word', state='disabled', selectbackground=ACCENT,
                              spacing1=px(2))
        self.output.place(x=px(14), y=px(12), relwidth=1, relheight=1, width=-px(34), height=-px(24))
        self.output.tag_configure('bad', foreground=BAD)
        self.output.tag_configure('warn', foreground=WARN)
        self.output.tag_configure('start', foreground='#7fabff')
        self.slider = tk.Frame(self.log_box, bg='#3a4452', cursor='arrow')
        self.output.configure(yscrollcommand=self.scrolled)
        self.slider.bind('<B1-Motion>', self.drag)

    def advanced(self, show=None):
        show = not self.extra.winfo_manager() if show is None else show
        if show:
            self.extra.pack(fill='x', pady=(self.px(8), 0))
        else:
            self.extra.pack_forget()
        self.relabel(self.more, ('\u25be' if show else '\u25b8') + '  Advanced options')
        self.fit()

    def details(self, show=None):
        show = not self.log_box.winfo_manager() if show is None else show
        if show:
            self.log_box.pack(fill='both', expand=True, pady=(self.px(14), 0))
        else:
            self.log_box.pack_forget()
        self.relabel(self.fold, ('\u25be  Hide' if show else '\u25b8  Show') + ' details')
        self.fit()

    def relabel(self, button, text):
        button.configure(width=button.font.measure(text) + self.px(6))
        button.set(text=text)

    def fit(self):
        """the window as high as its content, as far as the screen allows"""
        root = self.root
        if root.state() != 'normal':
            return
        self.layout(root.winfo_width())
        room = root.winfo_screenheight() - self.px(90)
        h = min(root.winfo_reqheight(), room)
        root.minsize(self.px(620), min(h, self.px(480)))
        y = max(0, min(root.winfo_y(), room - h + self.px(10)))
        root.geometry('%dx%d+%d+%d' % (root.winfo_width(), h, root.winfo_x(), y))

    def scrolled(self, first, last):
        first, last = float(first), float(last)
        if last - first >= 1:
            self.slider.place_forget()
        else:
            self.slider.place(relx=1, x=-self.px(12), width=self.px(5), rely=.05 + .9 * first,
                              relheight=max(.06, .9 * (last - first)))

    def drag(self, event):
        height = max(1, self.log_box.winfo_height())
        self.output.yview_moveto(((event.y_root - self.log_box.winfo_rooty()) / height - .05) / .9)

    def choose(self, slot):
        self.slot = slot
        for value, button in self.slots.items():
            button.set(kind='chosen' if value == slot else 'secondary')

    def copy_log(self):
        self.root.clipboard_clear()
        self.root.clipboard_append(self.output.get('1.0', 'end').strip() + '\n')
        self.relabel(self.copy, 'Copied')
        self.root.after(1500, lambda: self.relabel(self.copy, 'Copy log'))

    def status(self, title, text, colour, part=0):
        self.title.configure(text=title)
        self.text.configure(text=text)
        self.dot.paint(colour, colour)
        self.bar.show(part, colour if colour != FAINT else ACCENT)
        if not self.busy:
            self.count.configure(text='')
        self.fit()

    def ask(self, title, text, yes, danger=False):
        """a question over the window: True when `yes` was chosen"""
        answer = []
        box = tk.Toplevel(self.root, bg=CARD)
        box.withdraw()
        box.title(self.core.APP_NAME)
        box.resizable(False, False)
        box.transient(self.root)
        body = tk.Frame(box, bg=CARD)
        body.pack(padx=self.px(24), pady=self.px(22))
        self.label(body, title, 12, bold=True).pack(anchor='w')
        self.label(body, text, 10, MUTED, wraplength=self.px(360)).pack(anchor='w', pady=(self.px(6), self.px(20)))
        row = tk.Frame(body, bg=CARD)
        row.pack(anchor='e')
        def end(value):
            answer.append(value)
            box.destroy()
        cancel = Button(row, self, 'Cancel', lambda: end(False))
        cancel.pack(side='left', padx=(0, self.px(10)))
        Button(row, self, yes, lambda: end(True), 'danger' if danger else 'primary').pack(side='left')
        box.bind('<Escape>', lambda _e: end(False))
        self.place(box, self.root)
        box.deiconify()
        box.grab_set()
        cancel.focus_set()
        box.wait_window()
        return bool(answer and answer[0])

    def close(self):
        if not self.busy or self.ask('Close the installer?', 'It is still working on the head unit.', 'Close', True):
            self.root.destroy()

    # ---------------------------------------------------------------- the work
    def idle(self):
        core = self.core
        self.sizes, version = {}, ''
        try:
            manifest = json.loads((core.payload_dir() / 'manifest.json').read_text(encoding='utf-8'))
            version = manifest.get('version', '?')
            self.total = len(manifest['files'])
            self.write('Package: %s (%d files)' % (version, self.total))
            self.version.configure(text='Version ' + version.split('+')[0])
            self.status('Ready', 'Enter the root password, then click %s.' % core.tr('install'), FAINT)
        except Exception as exc:
            self.total = 0
            self.write('%s: payload: %s' % (core.tr('error'), exc))
            self.status('The package is missing', 'This installer has nothing to install: %s' % exc, BAD)
        if core.paramiko is None:
            self.write(core.tr('no_paramiko'))
            self.status(core.tr('error'), core.tr('no_paramiko'), BAD)

    def write(self, text):
        tag = ('bad' if text.startswith(self.core.tr('error')) else 'warn' if text.startswith(('WARNING', 'Note'))
               else 'start' if text.startswith('---') else '')
        self.output.configure(state='normal')
        self.output.insert('end', text + '\n', tag)
        self.output.see('end')
        self.output.configure(state='disabled')

    def start(self, action, title, extra=None):
        core = self.core
        if self.busy:
            return
        with_ssh = action != 'reboot' or bool(self.password.value.get() or self.args.key)
        if core.paramiko is None and action != 'reboot':
            self.status(core.tr('error'), core.tr('no_paramiko'), BAD)
            return
        host, user, password = self.host.value.get().strip(), self.user.value.get().strip(), self.password.value.get()
        if not host:
            self.host.complain()
            self.status('IP address missing', 'The head unit usually answers at %s.' % core.DEFAULT_HOST, WARN)
            return
        if with_ssh and not password and not self.args.key:
            self.password.complain()
            self.status('Password missing', 'Enter the root password of the head unit.', WARN)
            return
        try:
            port = int(self.port.value.get())
        except ValueError:
            self.advanced(True)
            self.port.complain()
            self.status('Port missing', 'The port is a number, usually %d.' % core.DEFAULT_PORT, WARN)
            return
        slot, args = self.slot, self.args
        self.busy, self.action, self.files, self.notes = True, action, 0, []
        for button in self.buttons:
            button.set(enabled=False)
        self.reboot_button.set(kind='secondary')
        self.go.set(kind='primary')
        self.write('--- %s %s' % (time.strftime('%H:%M:%S'), title))
        self.status(title, 'Connecting to %s \u2026' % host, ACCENT, None)
        log = lambda text: self.messages.put(('log', str(text)))

        def work():
            nbt, problem = None, None
            try:
                if with_ssh and core.paramiko is not None:
                    nbt = core.Nbt(host, port, user, password=password or None, key_file=args.key, log=log)
                if action == 'logs':
                    core.save_logs(nbt, log, extra, args.root)
                elif action == 'install':
                    core.install(nbt, log, args.root, slot=slot)
                elif action == 'reboot':
                    core.reboot(nbt, log, host=host)
                else:
                    core.uninstall(nbt, log, args.root)
            except core.InstallError as exc:
                problem = str(exc)
            except Exception as exc:  # unexpected: show it instead of dying silently
                problem = '%s: %s' % (type(exc).__name__, exc)
            finally:
                if problem:
                    log('%s: %s' % (core.tr('error'), problem))
                try:
                    if nbt:
                        nbt.close()
                finally:
                    self.messages.put(('done', problem))

        threading.Thread(target=work, daemon=True).start()

    def pump(self):
        while not self.messages.empty():
            kind, value = self.messages.get()
            if kind == 'log':
                self.write(value)
                self.follow(value)
            else:
                self.finished(value)
        self.root.after(60, self.pump)

    def follow(self, line):
        """the status from what the work reports"""
        if line.startswith(('WARNING', 'Note')):
            self.notes.append(line)
        file = re.match(r'  (write|same) +(\S+)', line)
        if file and self.action == 'install' and self.total:
            self.files += 1
            part = min(self.files, self.total)
            self.text.configure(text=('Writing ' if file.group(1) == 'write' else 'Already up to date: ') + file.group(2))
            self.count.configure(text='%d of %d' % (part, self.total))
            self.bar.show((part - 1) / self.total)      # said before the file is written
        elif line.startswith('SSH ') and '@' in line:
            self.text.configure(text='Connected. Checking the head unit \u2026')
        elif line == self.core.tr('ssh_check'):
            self.text.configure(text=line)

    def finished(self, problem):
        core, action = self.core, self.action
        self.busy = False
        for button in self.buttons:
            button.set(enabled=True)
        if problem:
            self.status({'install': 'The install did not finish', 'uninstall': 'The uninstall did not finish',
                         'logs': 'The logs were not saved', 'reboot': 'The head unit was not rebooted'}[action],
                        problem, BAD, 1)
            self.details(True)
            return
        title, text = {
            'install': ('Installed', 'Now click %s. Android Auto is then under MENU > Multimedia.'
                        % core.tr('reboot')),
            'uninstall': ('Uninstalled', core.tr('done_uninstall')),
            'logs': ('Logs saved', self.saved_to),
            'reboot': ('Rebooting', core.tr('rebooted')),
        }[action]
        if action == 'install':      # the next step
            self.reboot_button.set(kind='primary')
            self.go.set(kind='secondary')
        self.status(title, '\n\n'.join([text] + self.notes), WARN if self.notes else OK, 1)

    def install(self):
        self.start('install', 'Installing')

    def uninstall(self):
        if self.ask('Uninstall Android Auto?', self.core.tr('confirm_uninstall'), self.core.tr('uninstall'), True):
            self.start('uninstall', 'Uninstalling')

    def reboot(self):
        if self.ask('Reboot now?', self.core.tr('confirm_reboot'), 'Reboot'):
            self.start('reboot', 'Rebooting')

    def logs(self):
        target = filedialog.asksaveasfilename(parent=self.root, defaultextension='.zip',
                                              initialfile='nbt-aa-logs-%s.zip' % time.strftime('%Y%m%d-%H%M%S'))
        if target:
            self.saved_to = target
            self.start('logs', 'Saving logs', target)

    saved_to = ''


def run(core, args):
    Window(core, args).root.mainloop()

#!/usr/bin/env python3
"""Build GSX View / GSX Grid on the headless emulator and drive them with scripted clicks and keys, saving screenshots.

Needs the cidergs-headless tool from the iigs-dev skill repo (tools/cidergs-headless, built with make) and the
user's own ROM 03, ORCA boot disk and Byteworks.po. Screen coordinates are 640x400; in a screenshot add about
(32, 32) for the border. Evidence level [emu].

  python3 tools/gsx_headless_ui.py --cgh DIR --rom ROM03 --boot-disk HD.2mg --orca-disk Byteworks.po \
      --src-disk GSX-SEG19.2mg --src-volume GSX.SEG19 --office-disk GSX-OFFICE.2mg --png-dir shots --app grid
"""
import argparse, os, sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cgh", required=True, help="path to tools/cidergs-headless")
    ap.add_argument("--rom", required=True); ap.add_argument("--boot-disk", required=True)
    ap.add_argument("--orca-disk", required=True); ap.add_argument("--src-disk", required=True)
    ap.add_argument("--src-volume", required=True); ap.add_argument("--office-disk", required=True)
    ap.add_argument("--png-dir", required=True); ap.add_argument("--app", choices=["grid", "view", "slides", "office"], required=True)
    a = ap.parse_args()
    sys.path.insert(0, os.path.join(a.cgh, "tools"))
    from cgh import Cgh
    from orca import Orca
    os.makedirs(a.png_dir, exist_ok=True)
    shot = lambda m, n: m.png(os.path.join(a.png_dir, "%s_%s.png" % (a.app, n)))
    # Two emulator sessions: one builds, a fresh one runs. After `execute buildslides` the ORCA shell answers
    # "File not found" to every later command (even `filetype` on its own scratch file), so a program cannot be
    # started in the session that built Slides; the linked file itself is fine (lessons-gsx.md, L-030).
    work = os.path.abspath(os.path.join(a.png_dir, "build-" + a.app)); os.makedirs(work, exist_ok=True)
    disks = {"s7d1": a.boot_disk, "s7d2": a.orca_disk, "s7d3": a.src_disk, "s7d4": a.office_disk}
    with Cgh(rom=a.rom, disks=disks, speed=3, cwd=work) as m:
        o = Orca(m).start()
        m.speed(3, zip_mhz=128)                        # L-024
        o.run("prefix :%s:SRC" % a.src_volume)
        o.run("execute compall", timeout_s=900)
        deps = ["view", "grid", "office", "slides"] if a.app == "office" else [a.app]
        for dep in sorted(deps, key=lambda d: d == "slides"):      # Slides last: the shell is unusable after it
            out = o.run("execute build" + dep, timeout_s=900)
            print("build%s tail:" % dep, out[-200:].replace("\n", " | "))
        m.run(seconds=5)
        built = m.disk_copies["s7d3"]
    disks["s7d3"] = built
    with Cgh(rom=a.rom, disks=disks, speed=3) as m:
        o = Orca(m).start()
        m.speed(3, zip_mhz=128)
        o.run("prefix :%s:SRC" % a.src_volume)
        o.clear()
        m.type({"view": "gsxwrite", "grid": "gsxgrids"}.get(a.app, "gsx" + a.app) + "\r"); m.run(seconds=15); shot(m, "1_open")
        if a.app == "grid":
            m.click(133, 183); m.run(seconds=2); m.type("500\r"); m.run(seconds=3); shot(m, "2_b3")
            m.click(197, 159); m.run(seconds=2); m.type("=B2*2\r"); m.run(seconds=3); shot(m, "3_formula")
            # editing (0.3): range by Shift+Down, styles, copy and paste of formulas, AutoSum, fill, formats
            def down(shift=False):
                if shift: m.key(0x38, down=True)
                m.key(0x3D); m.key(0x38, down=False) if shift else None; m.run(seconds=1)
            m.click(133, 159); m.run(seconds=2); down(True); down(True); m.hotkey("b", apple=True); m.run(seconds=3); shot(m, "3b_bold_range")
            m.hotkey("c", apple=True); m.run(seconds=2); m.click(261, 159); m.run(seconds=2); m.hotkey("v", apple=True); m.run(seconds=4); shot(m, "3c_pasted")
            m.click(133, 231); m.run(seconds=2); m.hotkey("=", apple=True); m.run(seconds=4); shot(m, "3d_autosum")
            m.click(325, 159); m.run(seconds=2); m.type("7\r"); m.run(seconds=2); m.click(325, 159); m.run(seconds=2); down(True); down(True)
            m.hotkey("d", apple=True); m.run(seconds=4); shot(m, "3e_fill_down")
            m.hotkey("s", apple=True); m.run(seconds=5); shot(m, "4_save_dialog")
            m.type("RT1\r"); m.run(seconds=6)                       # Save As ... RT1
            m.hotkey("o", apple=True); m.run(seconds=5); shot(m, "5_open_dialog")
            m.type("RT1"); m.run(seconds=2); m.type("\r"); m.run(seconds=6); shot(m, "6_reopened")   # expect B3 500, Total 1,700.00
        elif a.app == "office":
            m.type("g"); m.run(seconds=15); shot(m, "2_after_g")            # expect GSX Grid with the budget sample
            m.hotkey("q", apple=True); m.run(seconds=12); shot(m, "3_after_quit")   # expect the start screen again (or the shell)
            m.click(200, 150); m.run(seconds=15); shot(m, "4_after_click")  # click the Word row: expect GSX View
            m.hotkey("q", apple=True); m.run(seconds=12)
            m.type("s"); m.run(seconds=15); shot(m, "5_slides")             # expect GSX Slides with the intro deck
            m.hotkey("g", apple=True); m.run(seconds=4); shot(m, "6_show1")
            m.type(" "); m.run(frames=3); shot(m, "7_mid_transition"); m.run(seconds=4); shot(m, "8_show2")
            m.key(0x33); m.run(seconds=4); shot(m, "9_back_to_1")          # Delete = previous slide
            m.type("q"); m.run(seconds=2); m.hotkey("q", apple=True); m.run(seconds=12); shot(m, "10_after_quit")
        elif a.app == "slides":
            m.hotkey("g", apple=True); m.run(seconds=3); shot(m, "2_show1")
            m.type(" "); m.run(seconds=4); shot(m, "3_show2")
            m.key(0x33); m.run(seconds=4); shot(m, "4_back_to_1")          # Delete = previous slide
        else:
            m.hotkey("n", apple=True); m.run(seconds=3)
            m.type("Hello "); m.hotkey("b", apple=True); m.type("bold"); m.hotkey("b", apple=True); m.type(" plain\r")
            m.hotkey("e", apple=True); m.type("centered"); m.run(seconds=3); shot(m, "2_new_styles")
            m.hotkey("s", apple=True); m.run(seconds=5); m.type("RT2\r"); m.run(seconds=6); shot(m, "3_saved")   # Save As ... RT2
            # 0.2 checks in the same session (a relaunch after a quit is flaky in the harness):
            m.type("AB"); m.run(seconds=2); shot(m, "4_typed_ab")
            m.hotkey("z", apple=True); m.run(seconds=2); shot(m, "5_undo")             # expect only A typed after "centered"
            m.hotkey("y", apple=True); m.run(seconds=2); shot(m, "6_redo")             # expect AB back
            m.run(seconds=1); shot(m, "6b_blink_a"); m.run(seconds=1); shot(m, "6c_blink_b")   # the caret should differ
            # font, size, clear formatting:
            m.hotkey("a", apple=True); m.hotkey("3", apple=True); m.run(seconds=3); shot(m, "6d_helvetica")
            m.hotkey("=", apple=True); m.run(seconds=3); m.hotkey("=", apple=True); m.run(seconds=3); shot(m, "6e_bigger")
            m.hotkey("p", apple=True); m.run(seconds=3); shot(m, "6f_plain")
            m.key(0x3C); m.run(seconds=1)                                             # right arrow: drop the selection
            m.hotkey("4", apple=True); m.hotkey("=", apple=True); m.type(" Times"); m.run(seconds=3); shot(m, "6g_pending")
            m.key(0x3A, down=True); m.key(0x3B, down=True); m.key(0x3B, down=False); m.key(0x3A, down=False); m.run(seconds=2); m.type("Y"); m.run(seconds=2); shot(m, "7_word_left_then_y")
            m.hotkey("s", apple=True); m.run(seconds=6)                              # save to RT2, then round-trip it
            m.hotkey("n", apple=True); m.run(seconds=4)
            m.hotkey("o", apple=True); m.run(seconds=5); m.type("RT2"); m.run(seconds=2); m.type("\r"); m.run(seconds=8); shot(m, "7b_reopened")
            # 0.3: styles, justify, indent, spacing, find and replace
            m.hotkey("n", apple=True); m.run(seconds=4)
            m.type("Heading\r"); m.type("the quick brown fox jumps over the lazy dog and then the dog sleeps until the fox comes back again to play\r")
            m.hotkey("j", apple=True); m.hotkey("a", apple=True); m.hotkey("j", apple=True); m.run(seconds=4); shot(m, "7c_justified")
            m.hotkey("]", apple=True); m.run(seconds=4); shot(m, "7d_indented")
            m.hotkey("h", apple=True); m.run(seconds=3); m.type("dog\r"); m.run(seconds=3); m.type("cat\r"); m.run(seconds=5); shot(m, "7e_replaced")
            m.hotkey("f", apple=True); m.run(seconds=3); shot(m, "7f_find_window"); m.type("fox\r"); m.run(seconds=4); shot(m, "7g_found")
            m.hotkey("g", apple=True); m.run(seconds=4); shot(m, "7h_found_again")
            m.hotkey("s", apple=True); m.run(seconds=5); m.type("RT3\r"); m.run(seconds=6)
            m.type("Z"); m.run(seconds=2)                                             # dirty again for the prompt checks
            m.hotkey("n", apple=True); m.run(seconds=3); shot(m, "8_ask_on_new")       # expect the Save changes? window
            m.type("c"); m.run(seconds=3); shot(m, "9_after_cancel")                  # expect the document unchanged
            m.hotkey("q", apple=True); m.run(seconds=3); shot(m, "10_ask_on_quit")
            m.type("d"); m.run(seconds=15); shot(m, "11_after_discard")               # expect the shell, no further prompt


if __name__ == "__main__":
    main()

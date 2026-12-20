#!/usr/bin/env python3
"""Validate a Little Book story and say how long it takes to read.

    tools/story.py data/stories/little-book.story
    tools/story.py data/stories/little-book.story --header include/core/builtin_story.h
    tools/story.py data/stories/little-book.story --header include/core/builtin_story.h --check

The limits are read out of include/core/story.h - the same constants the
firmware enforces - so the two cannot drift apart. The text wrapping here is a
copy of wrapScene() in src/core/story.cpp, and a test pins them together: if
the firmware fits a line, this says it fits too.

Errors (exit 1) are things the game would refuse to load or a reader would run
into: an unknown @art, a choice pointing nowhere, a scene nobody can reach,
text that needs more lines than the page holds. Warnings are style, not
breakage.
"""

import argparse
import re
import sys
from collections import deque
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
STORY_HEADER = ROOT / "include/core/story.h"


def load_limits():
    """The limits and art names, parsed out of include/core/story.h."""
    text = STORY_HEADER.read_text()
    limits = {}
    for name in ("kStoryMaxScenes", "kStoryMaxChoices", "kStoryMaxIdLength", "kStoryMaxArtLength",
                 "kStoryMaxItemLength", "kStoryMaxTextLines", "kStoryMaxTextChars",
                 "kStoryChoiceChars", "kStoryLineChars", "kStoryLinesPerPage"):
        m = re.search(rf"\b{name}\s*=\s*(\d+)", text)
        if not m:
            raise SystemExit(f"could not find {name} in {STORY_HEADER}")
        limits[name] = int(m.group(1))
    m = re.search(r"kStoryArtNames\[\]\s*=\s*\{(.*?)\};", text, re.S)
    if not m:
        raise SystemExit(f"could not find kStoryArtNames in {STORY_HEADER}")
    arts = re.findall(r'"([^"]+)"', m.group(1))
    limits["arts"] = arts
    return limits


class Scene:
    def __init__(self, name, line):
        self.name = name
        self.line = line
        self.art = None
        self.take = None
        self.text_lines = []          # (text, line number)
        self.choices = []             # (label, item or None, target, line number)


def parse(text, limits):
    scenes, errors = [], []
    by_name = {}
    current = None
    for number, raw in enumerate(text.splitlines(), start=1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("::"):
            name = line[2:].strip()
            if not name:
                errors.append(f"line {number}: a scene needs a name after ::")
                continue
            if len(name) > limits["kStoryMaxIdLength"]:
                errors.append(f"line {number}: scene name '{name}' is longer than "
                              f"{limits['kStoryMaxIdLength']} characters")
            if name in by_name:
                errors.append(f"line {number}: scene '{name}' already exists (line {by_name[name].line})")
                continue
            current = Scene(name, number)
            by_name[name] = current
            scenes.append(current)
            continue
        if current is None:
            errors.append(f"line {number}: text before the first scene (start with :: start)")
            continue
        if line.startswith("@"):
            word, _, rest = line.partition(" ")
            value = rest.strip()
            if word == "@art":
                if not value:
                    errors.append(f"line {number}: @art needs a picture name")
                elif value not in limits["arts"]:
                    errors.append(f"line {number}: unknown @art '{value}' "
                                  f"(have: {', '.join(limits['arts'])})")
                else:
                    current.art = value
            elif word == "@take":
                if not value:
                    errors.append(f"line {number}: @take needs an item name")
                elif len(value) > limits["kStoryMaxItemLength"]:
                    errors.append(f"line {number}: item name '{value}' is longer than "
                                  f"{limits['kStoryMaxItemLength']} characters")
                else:
                    current.take = value
            else:
                errors.append(f"line {number}: unknown @ directive '{word}' (only @art and @take)")
            continue
        if line.startswith("-"):
            if "->" not in line:
                errors.append(f"line {number}: a choice needs -> and the scene it goes to")
                continue
            label_part, _, target = line[1:].partition("->")
            label = label_part.strip()
            target = target.strip()
            item = None
            if label.endswith("]"):
                opener = label.rfind("[")
                if opener < 0:
                    errors.append(f"line {number}: a [item] in a choice needs its [ as well")
                    continue
                item = label[opener + 1:-1].strip()
                label = label[:opener].strip()
                if not item:
                    errors.append(f"line {number}: the [item] in a choice is empty")
                    continue
                if len(item) > limits["kStoryMaxItemLength"]:
                    errors.append(f"line {number}: item name '{item}' is longer than "
                                  f"{limits['kStoryMaxItemLength']} characters")
            if not target:
                errors.append(f"line {number}: a choice needs a scene name after ->")
                continue
            if len(target) > limits["kStoryMaxIdLength"]:
                errors.append(f"line {number}: target '{target}' is longer than "
                              f"{limits['kStoryMaxIdLength']} characters")
            if not label:
                errors.append(f"line {number}: a choice needs words on it")
                continue
            if len(label) > limits["kStoryChoiceChars"]:
                errors.append(f"line {number}: choice '{label}' is longer than "
                              f"{limits['kStoryChoiceChars']} characters (it is drawn big)")
            current.choices.append((label, item, target, number))
            continue
        current.text_lines.append((line, number))

    # Cross checks that need the whole file.
    if not scenes:
        errors.append("no scenes")
        return scenes, by_name, errors
    if scenes[0].name != "start":
        errors.append(f"line {scenes[0].line}: the first scene must be called start "
                      f"(it is '{scenes[0].name}')")
    for s in scenes:
        if len(s.choices) > limits["kStoryMaxChoices"]:
            errors.append(f"line {s.line}: scene '{s.name}' has {len(s.choices)} choices, "
                          f"the limit is {limits['kStoryMaxChoices']}")
        if len(s.text_lines) > limits["kStoryMaxTextLines"]:
            errors.append(f"line {s.line}: scene '{s.name}' has {len(s.text_lines)} lines of text, "
                          f"the limit is {limits['kStoryMaxTextLines']}")
        chars = sum(len(t) for t, _ in s.text_lines)
        if chars > limits["kStoryMaxTextChars"]:
            errors.append(f"line {s.line}: scene '{s.name}' has {chars} characters of text, "
                          f"the limit is {limits['kStoryMaxTextChars']}")
        lines = wrap(s, limits)
        cap = limits["kStoryLinesPerPage"] * 2
        if len(lines) > cap:
            errors.append(f"line {s.line}: scene '{s.name}' needs {len(lines)} lines of text, "
                          f"the page holds {cap} ({cap * limits['kStoryLineChars']} characters)")
        for label, item, target, number in s.choices:
            if target not in by_name:
                errors.append(f"line {number}: choice '{label}' points at '{target}', "
                              f"which is not a scene")

    # Reachability from the start.
    if scenes[0].name == "start":
        seen = {"start"}
        q = deque(["start"])
        while q:
            s = by_name[q.popleft()]
            for _, _, target, _ in s.choices:
                if target in by_name and target not in seen:
                    seen.add(target)
                    q.append(target)
        for s in scenes:
            if s.name not in seen:
                errors.append(f"line {s.line}: scene '{s.name}' cannot be reached from start")
    return scenes, by_name, errors


def wrap(scene, limits):
    """The same greedy wrap as wrapScene() in src/core/story.cpp."""
    width = limits["kStoryLineChars"]
    lines, cur = [], ""

    def flush():
        nonlocal cur
        if cur:
            lines.append(cur)
            cur = ""

    for text, _ in scene.text_lines:
        for word in text.split():
            while len(word) > 0:
                room = width - len(cur) - (1 if cur else 0)
                if len(word) <= room:
                    cur = (cur + " " + word) if cur else word
                    break
                if not cur:
                    cur = word[:width]
                    word = word[width:]
                    flush()
                else:
                    flush()
    flush()
    return lines


def stats(scenes, limits):
    endings = [s for s in scenes if not s.choices]
    words = sum(len(t.split()) for s in scenes for t, _ in s.text_lines)
    words += sum(len(label.split()) for s in scenes for label, _, _, _ in s.choices)
    items = sorted({s.take for s in scenes if s.take})
    choices = sum(len(s.choices) for s in scenes)
    # 180 words a minute is a comfortable read; a choice costs about two seconds.
    minutes = words / 180.0 + choices * 2.0 / 60.0
    return {"scenes": len(scenes), "endings": len(endings), "choices": choices, "items": items,
            "words": words, "minutes": minutes}


def emit_header(name, text):
    if ')STORY"' in text:
        raise SystemExit("the story contains the raw-string delimiter )STORY\" - rename it in the tool")
    lines = [
        "// Generated by tools/story.py from data/stories/little-book.story - do not edit.",
        "// The story the game plays when the card has no copy of its own: the same",
        "// text the card gets, so the reader has one code path either way.",
        "#pragma once",
        "",
        "#include <cstdint>",
        "",
        "namespace tama {",
        "",
        'inline constexpr char kBuiltinStory[] = R"STORY(' + text + ')STORY";',
        f"inline constexpr uint32_t kBuiltinStoryLength = {len(text.encode('utf-8'))};",
        "",
        "}  // namespace tama",
        "",
    ]
    return "\n".join(lines)


def main():
    ap = argparse.ArgumentParser(description="validate a .story file, or embed it in the firmware")
    ap.add_argument("story", help="the .story file")
    ap.add_argument("--header", help="write (or --check) this C header with the story in it")
    ap.add_argument("--check", action="store_true", help="fail if --header is out of date")
    args = ap.parse_args()

    limits = load_limits()
    path = Path(args.story)
    if not path.is_absolute():
        path = (Path.cwd() / path).resolve()
    text = path.read_text(encoding="utf-8")

    scenes, by_name, errors = parse(text, limits)
    for e in errors:
        print(f"{path.name}: {e}")
    if errors:
        print(f"\n{len(errors)} error(s) - the game would not load this story.")
        return 1

    st = stats(scenes, limits)
    minutes = st["minutes"]
    print(f"{path.name}: {st['scenes']} scenes, {st['endings']} endings, "
          f"{st['choices']} choices, {len(st['items'])} item(s)"
          + (f" ({', '.join(st['items'])})" if st["items"] else ""))
    print(f"  {st['words']} words, about {max(1, round(minutes))} min to read "
          f"({minutes:.1f} at 180 wpm + 2 s a choice)")
    if minutes < 8:
        print("  note: a 10-20 minute book is roughly 1800-3600 words")

    if args.header:
        out = Path(args.header)
        header = emit_header(path.name, text)
        if args.check:
            if not out.exists() or out.read_text() != header:
                print(f"{args.header} is out of date - run tools/story.py with --header")
                return 1
            print(f"  {args.header}: up to date")
        else:
            out.write_text(header)
            print(f"  wrote {args.header}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

"""Печать заметок к сборке HEAD. Для CI нужна полная история main с тегами."""

import os
import re
import subprocess
import sys


STABLE = re.compile(r"v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)")
DEFAULT_REPO = "belomaxorka/xefu-manager"


def git(*args):
    return subprocess.check_output(
        ["git", "--no-pager", *args], stderr=subprocess.DEVNULL
    ).decode("utf-8", "replace")


def previous(history):
    # И лёгкие, и аннотированные теги. Текущий релиз уже может быть помечен.
    by_commit = {}
    fmt = "%(refname:strip=2)%09%(objectname)%09%(*objectname)"
    for row in git("for-each-ref", "--format=" + fmt, "refs/tags/v*").split("\n"):
        fields = row.split("\t")
        if len(fields) != 3:
            continue
        tag, obj, peeled = fields
        if STABLE.fullmatch(tag) and len(tag) <= 48:
            by_commit.setdefault(peeled or obj, []).append(tag)
    for index, sha in enumerate(history[1:], 1):
        if sha in by_commit:
            tags = by_commit[sha]
            return index, max(tags, key=lambda t: tuple(map(int, t[1:].split("."))))
    return len(history), None


def area(path):
    if path.startswith(("src/update.", "src/cJSON.")):
        return "обновление профилей"
    if path.startswith("src/core."):
        return "выбор и восстановление ядра XeFu"
    if path.startswith("src/drive."):
        return "доступ к разделу совместимости"
    if path.startswith(("src/main.", "src/screen.")):
        return "интерфейс приложения"
    if path.startswith("tests/"):
        return "автономные тесты"
    if path.startswith((".github/", "tools/changelog.", "src/package.")):
        return "подготовка релизов"
    if path.startswith(("xe-net/", "src/build.", "prepare.")):
        return "сборка приложения"
    if path.startswith("licenses/"):
        return "сведения о лицензиях"
    if path.endswith(".md"):
        return "документация"
    return "файлы проекта"


def summary(sha):
    # Не включаем тела сообщений, авторов и имена файлов в текст релиза.
    # Явная заметка для пользователей имеет приоритет над темой коммита.
    raw = git("show", "-s", "--format=%s%n%(trailers:key=Release-note,valueonly)", sha)
    lines = [line.strip() for line in raw.splitlines() if line.strip()]
    line = lines[-1] if lines else ""
    if not re.fullmatch(r"[A-Za-zА-Яа-яЁё0-9][A-Za-zА-Яа-яЁё0-9 ,.()«»!?:+–—-]{2,219}", line):
        return None
    if re.search(r"(?i)\b(token|secret|password|bearer|пароль|токен|api.key)\b"
                 r"|[a-z0-9]{24}|(?:\d+\.){3}\d+|[a-z0-9-]+\.[a-z]{2,}", line):
        return None
    return line


def description(sha):
    line = summary(sha)
    if line:
        return line
    paths = git("show", "--format=", "--name-only", "--diff-merges=first-parent",
                "--no-renames", "-z", sha).split("\0")
    areas = sorted({area(p) for p in paths if p})
    if len(areas) > 1 and "файлы проекта" in areas:
        areas.remove("файлы проекта")
    if not areas:
        return "Служебное изменение"
    text = areas[0] if len(areas) == 1 else ", ".join(areas[:-1]) + " и " + areas[-1]
    return text[0].upper() + text[1:]


def main():
    repo = os.environ.get("GITHUB_REPOSITORY") or DEFAULT_REPO
    if not re.fullmatch(r"[a-zA-Z0-9-]{1,39}/[a-zA-Z0-9._-]{1,100}", repo) or repo.split("/")[1] in (".", ".."):
        raise ValueError
    if git("rev-parse", "--is-shallow-repository").strip() != "false":
        sys.exit("Для журнала изменений нужна полная история Git с тегами (fetch-depth: 0).")
    history = git("rev-list", "--first-parent", "HEAD").splitlines()
    if not history or not all(re.fullmatch(r"[0-9a-f]{40}(?:[0-9a-f]{24})?", h) for h in history):
        raise ValueError
    stop, tag = previous(history)
    title = f"Изменения после `{tag}`" if tag else "Изменения с начала проекта"
    lines = ["## " + title, ""]
    for sha in history[:stop]:
        link = f"https://github.com/{repo}/commit/{sha}"
        lines.append(f"- {description(sha)} ([`{sha[:8]}`]({link}))")
    sys.stdout.buffer.write(("\n".join(lines) + "\n").encode("utf-8"))


if __name__ == "__main__":
    try:
        main()
    except (subprocess.CalledProcessError, OSError, ValueError):
        sys.exit("Не удалось сформировать журнал. Проверьте историю Git и имя репозитория.")

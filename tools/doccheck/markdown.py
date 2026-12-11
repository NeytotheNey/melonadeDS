"""Markdown helpers shared by the doc checks."""
import re


def split_row(line):
    """Cells of a Markdown table row; `\\|` stays inside a cell."""
    cells = re.split(r"(?<!\\)\|", line.strip())
    return [cell.strip() for cell in cells[1:-1]]


def is_separator(cells):
    return all(set(cell) <= set("-: ") for cell in cells)


def anchor(heading):
    """The anchor Forgejo and GitHub give a heading."""
    heading = heading.replace("`", "")
    return re.sub(r"[^a-z0-9 _-]", "", heading.lower()).strip().replace(" ", "-")


def anchors(text):
    return {anchor(h) for h in re.findall(r"^#+ (.+)$", text, re.M)}


def tables(text):
    """(heading, header cells, body rows) for each table, outside code blocks."""
    heading, header, rows, in_code = "", None, [], False
    found = []
    for line in text.splitlines() + [""]:
        if line.startswith("```"):
            in_code = not in_code
        if in_code:
            continue
        if line.startswith("|"):
            cells = split_row(line)
            if header is None:
                header = cells
            elif not is_separator(cells):
                rows.append(cells)
            continue
        if header is not None:
            found.append((heading, header, rows))
            header, rows = None, []
        if line.startswith("#"):
            heading = line.lstrip("#").strip()
    return found


def broken_links(text, target_name, target_text):
    """Anchors in links to target_name that target_text has no heading for."""
    have = anchors(target_text)
    pattern = re.escape(target_name) + r"#([\w-]+)"
    return [a for a in re.findall(pattern, text) if a not in have]

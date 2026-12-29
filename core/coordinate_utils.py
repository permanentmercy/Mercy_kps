"""Shared coordinate conversion helpers for DisplayWindow, GridCanvas, KeyWidget, RainOverlay."""


def get_display_window_mapped_size(dw_cfg: dict, keys: list[dict] | None = None) -> tuple[int, int]:
    base_w = dw_cfg.get("width", 1000)
    base_h = dw_cfg.get("height", 600)
    editor_key_size = dw_cfg.get("editor_key_size", 60)
    if editor_key_size <= 0:
        editor_key_size = 60
    scale_factor = 60.0 / editor_key_size
    mapped_w = int(base_w * scale_factor)
    mapped_h = int(base_h * scale_factor)

    # Ensure DisplayWindow expands if keys are placed in extended grid cells
    if keys:
        grid_size = dw_cfg.get("grid_size", 2)
        key_spacing = dw_cfg.get("key_spacing", 0)
        for k in keys:
            kx, ky, kw, kh = key_display_rect(k, grid_size, key_spacing)
            mapped_w = max(mapped_w, kx + kw + 40)
            mapped_h = max(mapped_h, ky + kh + 40)

    return mapped_w, mapped_h


def key_display_rect(key_cfg: dict, grid_size: int, key_spacing: int) -> tuple[int, int, int, int]:
    """Return (x, y, w, h) in DisplayWindow coordinates."""
    kw_w = int(key_cfg.get("display_width", key_cfg.get("width", 60)))
    kw_h = int(key_cfg.get("display_height", key_cfg.get("height", 60)))
    if grid_size == 0:
        pixel_x = float(key_cfg.get("x", 0))
        pixel_y = float(key_cfg.get("y", 0))
    else:
        pixel_x = float(key_cfg.get("x", 0) * (60.0 / grid_size))
        pixel_y = float(key_cfg.get("y", 0) * (60.0 / grid_size))
    mapped_x = int(pixel_x + (pixel_x / 60.0) * key_spacing)
    mapped_y = int(pixel_y + (pixel_y / 60.0) * key_spacing)
    return mapped_x, mapped_y, kw_w, kw_h


def get_canvas_cell_size(grid_size: int, editor_key_size: int, sx: float = 1.0, sy: float = 1.0) -> tuple[float, float]:
    """Return fixed square (cell_w, cell_h) in GridCanvas pixels (independent of window size)."""
    if editor_key_size <= 0:
        editor_key_size = 60
    scale_factor = editor_key_size / 60.0
    if grid_size == 0:
        return scale_factor, scale_factor
    cell = max(6.0, float(editor_key_size) / float(grid_size))
    return cell, cell


def key_canvas_rect(key_cfg: dict, grid_size: int, editor_key_size: int, sx: float = 1.0, sy: float = 1.0) -> tuple[int, int, int, int]:
    """Return (x, y, w, h) in GridCanvas pixels using fixed square grid cells and real display size."""
    if editor_key_size <= 0:
        editor_key_size = 60
    scale_factor = editor_key_size / 60.0
    cell_w, cell_h = get_canvas_cell_size(grid_size, editor_key_size)
    x = int(round(key_cfg.get("x", 0) * cell_w))
    y = int(round(key_cfg.get("y", 0) * cell_h))
    kw_w = key_cfg.get("display_width", key_cfg.get("width", 60))
    kw_h = key_cfg.get("display_height", key_cfg.get("height", 60))
    w = max(8, int(round(kw_w * scale_factor)))
    h = max(8, int(round(kw_h * scale_factor)))
    return x, y, w, h

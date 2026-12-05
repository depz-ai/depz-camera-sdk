"""The filters' records: plain frozen dataclasses, no behaviour. The client binding
carries this file as it is and fills the records from the C structs (contracts/sdk/
porting.md, "Vendored Python modules"). Each is public where its module re-exports it
(__module__: its public path)."""
from dataclasses import dataclass


@dataclass(frozen=True)
class FilterContext:
    """What a filter may need to know about the maps it is given.

    ``left_room_px`` — columns of real scene the model saw to the left
    of the map's first column. A pixel in column ``x`` whose disparity is
    larger than ``x + left_room_px`` had its match outside the picture.

    ``disparity_floor_px`` / ``disparity_ceiling_px`` — the range of
    disparities the model can output for these maps (the floor is the
    pipeline's ``disparity_offset_px``; the ceiling is ``None`` when the
    model declares none)."""

    left_room_px: int = 0
    disparity_floor_px: float = 0.0
    disparity_ceiling_px: "float | None" = None

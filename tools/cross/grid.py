"""Independent pixel oracle for the Living Canvas guest tests."""
from dataclasses import dataclass


def up(n):
    return (n + 2) // 3 * 3


@dataclass(frozen=True)
class Grid:
    unit: int
    width: int
    height: int
    left: int
    top: int

    @classmethod
    def screen(cls, width, height):
        unit = max(1, min(width // 159, height // 99))
        w, h = width // (3 * unit) * 3, height // (3 * unit) * 3
        return cls(unit, w, h, (width-w*unit)//2, (height-h*unit)//2)

    @classmethod
    def of(cls, monitor):
        return cls.screen(monitor.width, monitor.height)

    def point(self, x, y):
        return self.left + round(x * self.unit), self.top + round(y * self.unit)

    def rect(self, x, y, w, h):
        return *self.point(x, y), w * self.unit, h * self.unit

    def usable(self):
        return [0, 6, self.width, self.height-6]

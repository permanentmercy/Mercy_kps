import copy


class UndoManager:
    """Snapshot-based undo/redo stack for key layout edits."""

    def __init__(self, max_history: int = 50):
        self._max_history = max_history
        self._undo_stack: list[list[dict]] = []
        self._redo_stack: list[list[dict]] = []

    def clear(self):
        self._undo_stack.clear()
        self._redo_stack.clear()

    def push(self, keys_snapshot: list[dict]):
        snap = copy.deepcopy(keys_snapshot)
        if self._undo_stack and self._undo_stack[-1] == snap:
            return
        self._undo_stack.append(snap)
        if len(self._undo_stack) > self._max_history:
            self._undo_stack.pop(0)
        self._redo_stack.clear()

    def can_undo(self) -> bool:
        return len(self._undo_stack) > 0

    def can_redo(self) -> bool:
        return len(self._redo_stack) > 0

    def undo(self, current_keys: list[dict]) -> list[dict] | None:
        if not self._undo_stack:
            return None
        self._redo_stack.append(copy.deepcopy(current_keys))
        return copy.deepcopy(self._undo_stack.pop())

    def redo(self, current_keys: list[dict]) -> list[dict] | None:
        if not self._redo_stack:
            return None
        self._undo_stack.append(copy.deepcopy(current_keys))
        return copy.deepcopy(self._redo_stack.pop())

from PyQt6.QtCore import QObject, pyqtSignal


class EventBus(QObject):
    # Keyboard events
    key_pressed = pyqtSignal(str)   # key_code
    key_released = pyqtSignal(str)  # key_code

    # Config events
    config_changed = pyqtSignal(dict)
    associated_startup_changed = pyqtSignal()
    display_visibility_changed = pyqtSignal(bool)

    # Edit events
    edit_key_requested = pyqtSignal(str)  # key_id (or "" to deselect)
    selection_changed = pyqtSignal(list)  # list of selected key_ids


events = EventBus()

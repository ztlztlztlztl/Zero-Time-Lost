import uuid

from . import validation
from . import calendar_engine


def prepare_calendar(payload, now, existing=None):
    return calendar_engine.prepare_task_save(payload, existing, now)


def prepare_note(payload, existing_id=None):
    note = {key: value for key, value in payload.items() if value is not None}
    note["id"] = existing_id or note.get("id") or str(uuid.uuid4())
    allowed = (note.get("kind") == 2 or
               note.get("kind") == 1 and (note.get("targetType") == "website" or note.get("desktopOnly") is True))
    if not allowed:
        raise ValueError("只同步普通纸条和网站书签")
    validation.note(note)
    return note

"""Recording of the raw frames and their metadata (recording schema 6).

- ``recorder`` — :class:`MkvRecorder`: writes the MKV (the eyes' frames, the
  per-frame records, the camera's attachments).
- ``recording_controller`` — :class:`RecordingController`: the recording
  state behind ``pipeline.recording``.

The records (options, status, result) are in ``pipeline/types.py``; the
schema itself is ``sources/recording_schema.py``. Use it through
``pipeline.recording``.
"""

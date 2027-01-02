^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Changelog for package depz_camera
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

0.10.0 (2027-01-02)
-------------------
* ``slam:=true`` holds the calibration during a walk: a correction would move the
  picture under the map. When one is due, the log and ``/diagnostics``
  (``slam_recalibration``) say so, and the service ``slam/recalibrate`` takes it and
  begins a new walk in the same map.
* The log says when SLAM loses its place, when it finds it again, and when a walk is
  over, with its time, its length and its frames.
* A recording can be paused and jumps to a time: ``recording/pause``,
  ``recording/resume`` and ``recording/seek``, with the types of ``ros2 bag play``.
  With SLAM a jump begins a new walk.
* A recording with ``slam:=true`` no longer fails while SLAM prepares its tables for
  longer than ``stall_timeout_s``.
* Two cameras on one USB 2 bus that cannot carry both: the node says
  ``usb_bandwidth`` and names the other camera, where it said ``no_frames``. It tries
  again by itself, as before.

0.9.10 (2027-01-02)
-------------------
* A DEPZ Minima needs firmware 6, as the SDK 0.9.10 does. An older camera is refused
  until it is updated.

0.9.9 (2027-01-02)
------------------
* A DEPZ Varius needs firmware 28, a DEPZ Varius V firmware 29 and a DEPZ
  Clarity firmware 5, as the SDK 0.9.9 does. An older
  camera is refused until it is updated.
* ``/diagnostics``: ``slam_frames_at_start`` is the number of pictures that passed
  while SLAM was starting. ``slam_frames_skipped`` no longer counts them.

0.9.8 (2027-01-01)
------------------
* While the node downloads and prepares its depth model it says so: a line in the
  log every 10 seconds (the file, the megabytes, the time left; the seconds the
  preparation took the last time) and a ``/diagnostics`` status ``STARTING`` with
  the same as values (``preparing``, ``preparing_done_mb``, ...).
* ``fetch_model --prepare`` installs a missing engine pack and prepares the model
  on its engine too, so that the node's first start takes seconds.

0.9.7 (2027-01-01)
------------------
* Ctrl+C while the node downloads its depth model ends the node. It went on until
  the download was over.

0.9.6 (2027-01-01)
------------------
* Released with SDK 0.9.6.
* A DEPZ Varius needs firmware 12, a DEPZ Varius V firmware 13, a DEPZ Minima
  firmware 5 and a DEPZ Clarity firmware 4: the node refuses an older camera and
  says how to update it (README, "Update the camera's firmware").
* ``frame_rate`` on a Clarity stays at 30 at most; 60 is refused.
* The exposure and the gain beside each image of a Minima and of a Clarity are
  the camera's own too, as a Varius's are since 0.9.5.

0.9.5 (2026-12-31)
------------------
* Released with SDK 0.9.5.
* The exposure and the gain beside each image of a Varius (firmware 6 and later,
  a Varius V: 7) are the camera's own, also while its own automatic exposure runs.
* When a parameter call that switches the automatic exposure on is refused, the
  camera has its manual exposure and gain back, not the automatic's last ones.

0.9.4 (2026-12-31)
------------------
* Released with SDK 0.9.4.
* A test that every argument of the launch files reaches the nodes.

0.9.2 (2026-12-31)
------------------
* Released with SDK 0.9.2.
* ``slam:=true`` (off by default): the camera's path as odometry, a
  path and ``map -> odom -> base`` on ``/tf``, the map's points, and the map saved
  and loaded by services; ``depz_path_and_map.launch.py`` starts it. It needs
  the SDK's SLAM library, which is not a part of the package (README, Path and
  map). Without it nothing changes.
* ``slam/clear_map``: an empty map and a new walk from where the camera is; the
  saved file is not touched.
* With ``slam:=true`` the node takes the short exposures for a camera that moves
  by itself, for each exposure parameter that was not given.
* ``frame_rate``: the camera's frames a second, 60 and 90 where it has them. A
  rate it does not have stops the node and names those it has.
* ``slam_skipped_share`` in ``/diagnostics``: how many of 100 frames SLAM left
  out in the last 5 s. From 20 on, until it is below 15, the status is a warning; the
  log says that the computer cannot keep up, and when it does again.
* The launch files take ``loop:=false`` for a recording; it was only a parameter
  of the node, and a launch file ignored it without a word.
* ``gain_min``: the smallest gain of the automatic exposure. The same value as
  ``gain_max`` locks the gain.
* README: the viewer's exposure modes as parameters.
* ``depth_threads``: how many CPU threads the depth model runs on. Not given, it
  is the engine's own number as before; with ``slam:=true`` on a Raspberry Pi 5
  it is 1, so that SLAM takes every picture.

0.9.1 (2026-12-30)
------------------
* Released with SDK 0.9.1.
* ``blind/points`` (``blind_range_m``) is a wall once the last cloud is older
  than ``stall_timeout_s`` by its stamp, not that long after it came out: with a
  slow depth the Collision Monitor of Humble dropped the cloud before the wall
  was there and let a stopped robot go. A depth later than ``stall_timeout_s``
  now stops the robot while the camera streams. ``/diagnostics`` has
  ``cloud_age_s`` and says ``late`` (README, How late the depth may be).

0.9.0 (2026-12-30)
------------------
* Released with SDK 0.9.0.

0.8.4 (2026-12-29)
------------------
* Released with SDK 0.8.4.

0.8.3 (2026-12-29)
------------------
* Built with SDK 0.8.3: the first start after an installation no longer waits
  for a busy disk.

0.8.2 (2026-12-29)
------------------
* A DEPZ Clarity needs firmware 2: the node refuses one with firmware 1 and its
  log names the command that updates it (README, Update the camera's firmware).
* Built with SDK 0.8.2.

0.8.1 (2026-12-29)
------------------
* A DEPZ Varius needs firmware 8: the node refuses one with an older firmware
  and its log names the command that updates it (README, Update the camera's
  firmware). A DEPZ Varius V stays on firmware 7.
* Built with SDK 0.8.1.

0.8.0 (2026-12-28)
------------------
* A DEPZ Varius needs firmware 6 and a DEPZ Varius V firmware 7: the node refuses
  one with an older firmware and its log names the command that updates it
  (README, Update the camera's firmware).
* Built with SDK 0.8.0. A calibration that came from the website is kept on
  the computer (``~/.local/share/depz/calibrations``), so the camera opens again
  without a network.
* A request to the website ends after 2 seconds.

0.7.5 (2026-12-28)
------------------
* A DEPZ Varius V needs firmware 5: the node refuses one with an older firmware
  and its log names the command that updates it (README, Update the camera's
  firmware). With firmware 5 it has 1280x720 at 60 frames per second.
* ``depth_model:=default`` takes the model and the engine that belong together:
  on a Rockchip board (RK3588) ``lite-any-stereo-m`` on the NPU, about 10 depth
  frames a second. Before, the node ran ``lite-any-stereo`` on the CPU there,
  about 2.5. It never puts a neural model on the CPU by itself.
* The log line ``depth: <model> <variant> on <engine>`` names the engine that
  runs, ``doctor`` what the default is, ``fetch_model`` the engine of the files.
* ``-p recalibration:=off`` works: ROS reads ``off`` as a boolean. Another text
  parameter given as a boolean or a number is refused in words that say how to
  write it.

0.7.4 (2026-12-28)
------------------
* Released with SDK 0.7.4 (no driver changes).

0.7.3 (2026-12-28)
------------------
* A DEPZ Varius needs firmware 4 and a DEPZ Minima firmware 3: the node refuses
  one with an older firmware and its log names the command that updates it. On a robot: stop the node, then
  ``pip install -U depz-camera-tools`` in a venv and
  ``python -m depz_camera_tools.update_firmware``, once per camera (README,
  Update the camera's firmware).
* A Varius with firmware 4 and a Minima with firmware 3 have 1280x720 at 60 and
  640x360 at 90 frames per second.

0.7.2 (2026-12-27)
------------------
* Released with SDK 0.7.2 (no driver changes).

0.7.1 (2026-12-27)
------------------
* ``camera_clock`` (default ``true``): ``false`` times the frames by their
  arrival, not by the camera's own clock.
* ``left/time_offset``, ``right/time_offset``, ``left_raw/time_offset``,
  ``right_raw/time_offset``: when each pixel was exposed, seconds from the
  stamp (32FC1, latched, once per change). They replace the formula of the
  README.
* ``cloud_time`` (default ``false``): a field ``time`` in ``points``.
* ``input:=ros``: a pipeline made again after an error rectifies with the
  calibration of the topics; it had none.
* ``depz_cloud.launch.py`` with ``compressedDepth`` or ``compressed`` works on
  Jazzy: its ``republish`` takes the transports as parameters.

0.7.0 (2026-12-27)
------------------
* Exposure parameters that change while the node runs: ``auto_exposure``,
  ``exposure_priority`` (``low_blur`` for SLAM), ``exposure_min_ms``,
  ``exposure_max_ms``, ``gain_max``, ``exposure_lock``, ``exposure_ms``,
  ``gain``, ``white_balance_lock``, ``power_line_frequency``.
* ``metadata``: the exposure and gain of each frame, with its images' stamp, and
  the time of each captured row (README, The time of a pixel).
* ``depz_slam.launch.py``: the pair for stereo SLAM, with short exposures.

0.6.1 (2026-12-23)
------------------
* Released with SDK 0.6.1 (no driver changes).

0.6.0 (2026-12-23)
------------------
* The robot description moved to its own package, ``depz_description``
  (``$(find depz_description)/urdf/depz_camera.urdf.xacro``,
  ``ros2 launch depz_description depz_description.launch.py``), a second
  ``.deb`` (Architecture all); the driver no longer depends on xacro and
  robot_state_publisher.
* Names frozen for the first public release: the depth image is
  ``depth/image_rect`` (depth_image_proc's name), the blind wall
  ``blind/points`` (always about 10 Hz: empty while the camera sees).
* Default namespaces never hold the serial: ``depz``, ``depz_<i>`` (the i-th
  entry of ``cameras:=``), ``<family>_<i>`` for ``cameras:=all`` (by serial).
* ``recalibration`` (off | memory | store, default memory) and
  ``recalibration_web_copy``; their state in ``/diagnostics``.
* ``fetch_model``: a depth model's files downloaded before a robot is offline.
* ``calibration:=FILE``: the camera's calibration from a file (checked against
  the camera's serial; never another camera's), and ``save_calibration`` to
  write one; ``/diagnostics`` says where the calibration comes from.

0.5.4 (2026-12-16)
------------------
* First release of the package: DEPZ stereo cameras in ROS 2 (Humble and
  Jazzy) over the DEPZ camera SDK's public API (``depz/depz.hpp``), built
  outside the monorepo against the SDK's release archive.
* One node, ``camera_node``, for each camera, in a namespace of its own: the
  rectified stereo pair, ``camera_info`` (REP 104), metric depth (REP 118), an
  organized point cloud, TF (``/tf_static``) and ``/diagnostics``. What nobody
  listens to is not built.
* Depth on the CPU (the classical matcher) and, with the SDK's engine pack, on
  an NVIDIA GPU; the model, its variant and the engine are parameters.
* A camera that goes (a cable, a silent stream) is looked for again by its
  node; ``reconnect_timeout_s``, ``stall_timeout_s`` and ``exit_on_failure``
  say what a node does when it does not come back.
* ``input:=ros``: the node takes the stereo pair from ROS (a simulator)
  instead of a camera and publishes the same rectified pair and depth; an
  image is calibrated with the ``camera_info`` of its own stamp, so a
  calibration that changes mid-stream is that of its frame.
* The node is an rclcpp component (``depz_ros2::CameraNode``): ``container:=true``
  loads every camera into one component container, intra-process.
* ``depz_cameras.launch.py`` (one camera, ``cameras:=all``, a list of serials,
  recordings or ROS pairs), ``depz_cloud.launch.py`` (the point cloud built on
  another computer from the depth) and ``depz_description.launch.py`` (the
  camera's body in the robot's URDF, with ``depz_camera.urdf.xacro``).
* ``list_cameras`` and ``doctor``: the cameras the SDK can use, and what is
  missing on the machine (a udev rule, a group, a GPU engine pack, a version).
* The ``.deb`` for Humble and Jazzy (``packaging/``), which carries the SDK's
  libraries and the ``depz`` command.
* The standard ROS lint tests (ament_lint_common) and the contract tests of the
  node on the SDK's tiny stereo recording, no camera needed.

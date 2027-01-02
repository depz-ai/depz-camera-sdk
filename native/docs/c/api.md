<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from the headers in include/depz/. Do not edit. -->
# API reference

Generated from the public C headers `depz/depz.h` (with its parts `depz/base/*.h`),
`depz/inference.h` and `depz/depth.h` (`include/depz/`): their
declarations and doc-comments. Edit the doc-comments in the headers, not this file.

## Contents

- **Conventions**: [`DEPZ_API_VERSION`](#depz_api_version)
- **Status codes**: [`depz_status`](#depz_status), [`depz_status_code`](#depz_status_code), [`depz_status_name`](#depz_status_name), [`depz_version`](#depz_version), [`depz_error_t`](#depz_error_t), [`depz_last_error`](#depz_last_error), [`depz_last_error_details`](#depz_last_error_details), [`depz_last_error_message`](#depz_last_error_message)
- **Callbacks**: [`depz_progress_step`](#depz_progress_step), [`depz_progress_state`](#depz_progress_state), [`depz_progress_detail`](#depz_progress_detail), [`depz_progress_event_t`](#depz_progress_event_t), [`depz_progress_event_fn`](#depz_progress_event_fn), [`depz_progress_print`](#depz_progress_print), [`depz_log_level`](#depz_log_level), [`depz_log_fn`](#depz_log_fn)
- **Context and configuration**: [`depz_switch`](#depz_switch), [`depz_recal_mode`](#depz_recal_mode), [`depz_linux_backend`](#depz_linux_backend), [`DEPZ_TERM_*`](#depz_term_), [`depz_progress_mode`](#depz_progress_mode), [`depz_config_t`](#depz_config_t), [`depz_config_init`](#depz_config_init), [`depz_config_from_env`](#depz_config_from_env), [`depz_context`](#depz_context), [`depz_context_create`](#depz_context_create), [`depz_context_release`](#depz_context_release), [`depz_context_set_progress`](#depz_context_set_progress), [`depz_context_cache_dir`](#depz_context_cache_dir), [`depz_host_clock_ns`](#depz_host_clock_ns), [`depz_recal_profile`](#depz_recal_profile), [`depz_board_info_t`](#depz_board_info_t), [`depz_board_info`](#depz_board_info)
- **Cameras: identity is the serial**: [`depz_camera_state`](#depz_camera_state), [`depz_camera_status_t`](#depz_camera_status_t), [`depz_camera`](#depz_camera), [`depz_camera_list`](#depz_camera_list), [`depz_scan_options_t`](#depz_scan_options_t), [`depz_scan_options_init`](#depz_scan_options_init), [`depz_scan_cameras`](#depz_scan_cameras), [`depz_scan_cameras_with_options`](#depz_scan_cameras_with_options), [`depz_camera_list_count`](#depz_camera_list_count), [`depz_camera_list_status`](#depz_camera_list_status), [`depz_camera_list_camera`](#depz_camera_list_camera), [`depz_camera_list_release`](#depz_camera_list_release), [`depz_attached_camera_t`](#depz_attached_camera_t), [`depz_attached_list`](#depz_attached_list), [`depz_list_cameras`](#depz_list_cameras), [`depz_attached_list_count`](#depz_attached_list_count), [`depz_attached_list_at`](#depz_attached_list_at), [`depz_attached_list_release`](#depz_attached_list_release), [`depz_find_camera`](#depz_find_camera), [`depz_find_camera_with_options`](#depz_find_camera_with_options), [`depz_camera_from_usb_fd`](#depz_camera_from_usb_fd), [`depz_camera_on_usb_port`](#depz_camera_on_usb_port), [`depz_usb_device_add`](#depz_usb_device_add), [`depz_usb_device_remove`](#depz_usb_device_remove), [`depz_camera_event_kind`](#depz_camera_event_kind), [`depz_camera_event_t`](#depz_camera_event_t), [`depz_camera_event_wait`](#depz_camera_event_wait), [`depz_camera_release`](#depz_camera_release), [`depz_calibration_source`](#depz_calibration_source), [`depz_camera_info_t`](#depz_camera_info_t), [`depz_camera_info`](#depz_camera_info), [`depz_mode_t`](#depz_mode_t), [`depz_camera_mode_count`](#depz_camera_mode_count), [`depz_camera_mode_at`](#depz_camera_mode_at), [`depz_camera_family_modes_count`](#depz_camera_family_modes_count), [`depz_camera_family_mode_at`](#depz_camera_family_mode_at), [`depz_camera_family_mode`](#depz_camera_family_mode)
- **Camera models: the product catalog**: [`depz_camera_model_t`](#depz_camera_model_t), [`depz_camera_model_of_serial`](#depz_camera_model_of_serial), [`depz_camera_model_of_pid`](#depz_camera_model_of_pid), [`depz_camera_model_of_sku`](#depz_camera_model_of_sku), [`depz_camera_model_former_sku`](#depz_camera_model_former_sku)
- **Calibration**: [`depz_calibration`](#depz_calibration), [`depz_camera_calibration`](#depz_camera_calibration), [`depz_camera_stored_correction`](#depz_camera_stored_correction), [`depz_camera_corrected_calibration`](#depz_camera_corrected_calibration), [`depz_camera_clear_correction`](#depz_camera_clear_correction), [`depz_calibration_info_t`](#depz_calibration_info_t), [`depz_calibration_info`](#depz_calibration_info), [`depz_calibration_to_json`](#depz_calibration_to_json), [`depz_calibration_release`](#depz_calibration_release), [`depz_calibration_from_json`](#depz_calibration_from_json), [`depz_calibration_rescaled`](#depz_calibration_rescaled)
- **Frames: pulled, reference counted**: [`depz_frame`](#depz_frame), [`depz_pixel_format`](#depz_pixel_format), [`depz_image_kind`](#depz_image_kind), [`depz_image_t`](#depz_image_t), [`depz_eye`](#depz_eye), [`depz_frame_info_t`](#depz_frame_info_t), [`depz_frame_info`](#depz_frame_info), [`depz_frame_calibration`](#depz_frame_calibration), [`depz_clock_domain`](#depz_clock_domain), [`depz_time_source`](#depz_time_source), [`depz_frame_timing_t`](#depz_frame_timing_t), [`depz_frame_timing`](#depz_frame_timing), [`depz_picture`](#depz_picture), [`depz_frame_point_time`](#depz_frame_point_time), [`depz_frame_point_time_offsets`](#depz_frame_point_time_offsets), [`depz_frame_image`](#depz_frame_image), [`depz_frame_payload`](#depz_frame_payload), [`depz_frame_retain`](#depz_frame_retain), [`depz_frame_release`](#depz_frame_release)
- **Sources**: [`depz_source`](#depz_source), [`depz_source_create_camera`](#depz_source_create_camera), [`depz_source_set_base_calibration`](#depz_source_set_base_calibration), [`depz_replay_mode`](#depz_replay_mode), [`depz_replay_options_t`](#depz_replay_options_t), [`depz_replay_options_init`](#depz_replay_options_init), [`depz_source_create_recording`](#depz_source_create_recording), [`depz_source_open`](#depz_source_open), [`depz_source_grab`](#depz_source_grab), [`depz_source_close`](#depz_source_close), [`depz_source_release`](#depz_source_release), [`depz_source_info_t`](#depz_source_info_t), [`depz_source_info`](#depz_source_info), [`depz_source_anchors_t`](#depz_source_anchors_t), [`depz_source_stats_t`](#depz_source_stats_t), [`depz_source_stats`](#depz_source_stats), [`depz_source_pump_stats`](#depz_source_pump_stats), [`depz_source_anchors`](#depz_source_anchors), [`depz_source_fanout_fn`](#depz_source_fanout_fn), [`depz_source_add_fanout`](#depz_source_add_fanout), [`depz_source_remove_fanout`](#depz_source_remove_fanout), [`depz_source_decode_bgr`](#depz_source_decode_bgr), [`depz_source_decode_gray`](#depz_source_decode_gray)
- **Pipeline**: [`DEPZ_STREAM_*`](#depz_stream_), [`depz_drop_policy`](#depz_drop_policy), [`depz_roi_t`](#depz_roi_t), [`DEPZ_PROFILE_*`](#depz_profile_), [`depz_recal_config_t`](#depz_recal_config_t), [`depz_recal_config_init`](#depz_recal_config_init), [`depz_pipeline_config_t`](#depz_pipeline_config_t), [`depz_pipeline_config_init`](#depz_pipeline_config_init), [`depz_pipeline`](#depz_pipeline), [`depz_stage`](#depz_stage), [`depz_pipeline_create`](#depz_pipeline_create), [`depz_pipeline_start`](#depz_pipeline_start), [`depz_pipeline_get`](#depz_pipeline_get), [`depz_pipeline_request_photo`](#depz_pipeline_request_photo), [`depz_pipeline_wait_photo`](#depz_pipeline_wait_photo), [`depz_pipeline_stop`](#depz_pipeline_stop), [`depz_pipeline_release`](#depz_pipeline_release), [`depz_pipeline_reset_camera_source`](#depz_pipeline_reset_camera_source), [`depz_pipeline_last_error`](#depz_pipeline_last_error), [`depz_depth_scale_kind`](#depz_depth_scale_kind), [`depz_eyes_view`](#depz_eyes_view), [`depz_pipeline_info_t`](#depz_pipeline_info_t), [`depz_pipeline_info`](#depz_pipeline_info), [`depz_pipeline_filter_t`](#depz_pipeline_filter_t), [`depz_pipeline_filter_at`](#depz_pipeline_filter_at), [`depz_pipeline_source_info`](#depz_pipeline_source_info), [`depz_pipeline_metrics_t`](#depz_pipeline_metrics_t), [`depz_pipeline_metrics`](#depz_pipeline_metrics), [`depz_pipeline_set_streams`](#depz_pipeline_set_streams), [`depz_pipeline_calibration`](#depz_pipeline_calibration), [`depz_pipeline_set_calibration`](#depz_pipeline_set_calibration), [`depz_pipeline_apply_correction`](#depz_pipeline_apply_correction)
- **Recordings**: [`depz_recording_options_t`](#depz_recording_options_t), [`depz_recording_options_init`](#depz_recording_options_init), [`depz_recording_result_t`](#depz_recording_result_t), [`depz_recording_status_t`](#depz_recording_status_t), [`depz_recording_start`](#depz_recording_start), [`depz_recording_stop`](#depz_recording_stop), [`depz_recording_pause`](#depz_recording_pause), [`depz_recording_resume`](#depz_recording_resume), [`depz_recording_status`](#depz_recording_status), [`depz_recording_capture_still`](#depz_recording_capture_still), [`depz_source_recording_tracks_json`](#depz_source_recording_tracks_json), [`depz_source_embedded_camera_json`](#depz_source_embedded_camera_json)
- **Replay**: [`depz_replay_info_t`](#depz_replay_info_t), [`depz_source_replay_info`](#depz_source_replay_info), [`depz_source_recorded_camera_controls_json`](#depz_source_recorded_camera_controls_json), [`depz_source_recorded_pipeline_json`](#depz_source_recorded_pipeline_json), [`depz_source_base_calibration`](#depz_source_base_calibration), [`depz_source_active_calibration`](#depz_source_active_calibration), [`depz_source_replay_pause`](#depz_source_replay_pause), [`depz_source_replay_resume`](#depz_source_replay_resume), [`depz_source_replay_seek_us`](#depz_source_replay_seek_us), [`depz_source_replay_seek_frame`](#depz_source_replay_seek_frame), [`depz_source_replay_step`](#depz_source_replay_step), [`depz_source_replay_set_loop`](#depz_source_replay_set_loop), [`depz_replay_pause`](#depz_replay_pause), [`depz_replay_resume`](#depz_replay_resume), [`depz_replay_seek_us`](#depz_replay_seek_us), [`depz_replay_seek_frame`](#depz_replay_seek_frame), [`depz_replay_step`](#depz_replay_step), [`depz_replay_status_t`](#depz_replay_status_t), [`depz_replay_status`](#depz_replay_status)
- **Controls**: [`depz_scope`](#depz_scope), [`depz_control_type`](#depz_control_type), [`depz_control_t`](#depz_control_t), [`depz_enum_member_t`](#depz_enum_member_t), [`depz_camera_family_controls_count`](#depz_camera_family_controls_count), [`depz_camera_family_control_at`](#depz_camera_family_control_at), [`depz_camera_family_control_enum_member`](#depz_camera_family_control_enum_member), [`depz_controls_count`](#depz_controls_count), [`depz_controls_at`](#depz_controls_at), [`depz_control_get`](#depz_control_get), [`depz_control_enum_member`](#depz_control_enum_member), [`depz_control_set_number`](#depz_control_set_number), [`depz_control_set_text`](#depz_control_set_text), [`depz_controls_set_many_json`](#depz_controls_set_many_json), [`depz_controls_reset`](#depz_controls_reset), [`depz_source_controls_count`](#depz_source_controls_count), [`depz_source_controls_at`](#depz_source_controls_at), [`depz_source_control_get`](#depz_source_control_get), [`depz_source_control_enum_member`](#depz_source_control_enum_member), [`depz_source_control_set_number`](#depz_source_control_set_number), [`depz_source_set_initial_controls_json`](#depz_source_set_initial_controls_json), [`depz_source_set_exposure_poll_ns`](#depz_source_set_exposure_poll_ns)
- **The view window of a wide-angle camera**: [`DEPZ_VIEW_*`](#depz_view_), [`DEPZ_VIEW_DEPTH_*`](#depz_view_depth_), [`depz_view_geometry_t`](#depz_view_geometry_t), [`depz_frame_view`](#depz_frame_view), [`depz_frame_view_mask`](#depz_frame_view_mask), [`depz_frame_view_outline`](#depz_frame_view_outline), [`depz_calibration_view`](#depz_calibration_view), [`depz_calibration_view_mask`](#depz_calibration_view_mask), [`depz_calibration_view_outline`](#depz_calibration_view_outline), [`depz_calibration_view_coverage`](#depz_calibration_view_coverage), [`depz_calibration_view_direction_of_raw`](#depz_calibration_view_direction_of_raw), [`depz_view_pixel_to_ray`](#depz_view_pixel_to_ray), [`depz_view_ray_to_pixel`](#depz_view_ray_to_pixel), [`depz_view_disparity_to_range`](#depz_view_disparity_to_range)
- **Calibration: controls and the canvas**: [`depz_calibration_control_count`](#depz_calibration_control_count), [`depz_calibration_control_at`](#depz_calibration_control_at), [`depz_calibration_control_enum_member`](#depz_calibration_control_enum_member), [`depz_calibration_with_control_number`](#depz_calibration_with_control_number), [`depz_calibration_with_control_text`](#depz_calibration_with_control_text), [`depz_canvas_options_t`](#depz_canvas_options_t), [`depz_canvas_options_init`](#depz_canvas_options_init), [`depz_calibration_with_canvas`](#depz_calibration_with_canvas), [`depz_canvas_layout_t`](#depz_canvas_layout_t), [`depz_calibration_canvas_layout`](#depz_calibration_canvas_layout), [`depz_calibration_canvas_projection`](#depz_calibration_canvas_projection), [`depz_eye_rectification_t`](#depz_eye_rectification_t), [`depz_calibration_eye_rectification`](#depz_calibration_eye_rectification), [`depz_calibration_canvas_map`](#depz_calibration_canvas_map), [`depz_calibration_rectify`](#depz_calibration_rectify), [`depz_calibration_disparity_to_depth`](#depz_calibration_disparity_to_depth), [`depz_calibration_depth_to_point_cloud`](#depz_calibration_depth_to_point_cloud)
- **Recalibration**: [`depz_recal_state`](#depz_recal_state), [`depz_recal_grade`](#depz_recal_grade), [`depz_recal_distance`](#depz_recal_distance), [`depz_recal_status_t`](#depz_recal_status_t), [`depz_recal_status`](#depz_recal_status), [`depz_recal_unverified_reason`](#depz_recal_unverified_reason), [`depz_recal_configure`](#depz_recal_configure), [`depz_recal_trigger`](#depz_recal_trigger), [`depz_recal_reset`](#depz_recal_reset), [`depz_recal_set_reference_distance`](#depz_recal_set_reference_distance), [`depz_recal_event_kind`](#depz_recal_event_kind), [`depz_recal_event_t`](#depz_recal_event_t), [`depz_recal_history`](#depz_recal_history), [`depz_recal_history_get`](#depz_recal_history_get), [`depz_recal_history_count`](#depz_recal_history_count), [`depz_recal_history_at`](#depz_recal_history_at), [`depz_recal_history_release`](#depz_recal_history_release), [`depz_recal_sample_t`](#depz_recal_sample_t), [`depz_recal_samples`](#depz_recal_samples), [`depz_recal_samples_get`](#depz_recal_samples_get), [`depz_recal_samples_count`](#depz_recal_samples_count), [`depz_recal_samples_at`](#depz_recal_samples_at), [`depz_recal_samples_release`](#depz_recal_samples_release)
- **Extensions**: [`depz_error_set`](#depz_error_set), [`depz_frame_put_image`](#depz_frame_put_image), [`depz_source_vtable_t`](#depz_source_vtable_t), [`depz_source_create_custom`](#depz_source_create_custom), [`depz_decode_options_t`](#depz_decode_options_t), [`depz_decode_options_init`](#depz_decode_options_init), [`depz_decode_bgr`](#depz_decode_bgr), [`depz_stage_geometry_t`](#depz_stage_geometry_t), [`DEPZ_CANVAS_EYE_*`](#depz_canvas_eye_), [`depz_canvas_request_t`](#depz_canvas_request_t), [`depz_stage_vtable_t`](#depz_stage_vtable_t), [`depz_stage_create`](#depz_stage_create), [`depz_stage_release`](#depz_stage_release), [`depz_stage_info`](#depz_stage_info)
- **Settings (`depz/inference.h`)**: [`depz_inference_config_t`](#depz_inference_config_t), [`depz_inference_config_init`](#depz_inference_config_init), [`depz_inference_config_from_env`](#depz_inference_config_from_env), [`depz_inference_configure`](#depz_inference_configure)
- **Models and engines (`depz/inference.h`)**: [`depz_default_for`](#depz_default_for), [`depz_depth_output`](#depz_depth_output), [`depz_model_info_t`](#depz_model_info_t), [`depz_model_count`](#depz_model_count), [`depz_model_at`](#depz_model_at), [`depz_model_variant_t`](#depz_model_variant_t), [`depz_model_variant_at`](#depz_model_variant_at), [`depz_engine_class_t`](#depz_engine_class_t), [`depz_engine_class_code`](#depz_engine_class_code), [`depz_engine_info_t`](#depz_engine_info_t), [`depz_engine_list`](#depz_engine_list), [`depz_describe_engines`](#depz_describe_engines), [`depz_engine_list_count`](#depz_engine_list_count), [`depz_engine_list_at`](#depz_engine_list_at), [`depz_engine_list_release`](#depz_engine_list_release)
- **Engine packs: where the SDK's engines find their runtimes (`depz/inference.h`)**: [`depz_engine_add_search_path`](#depz_engine_add_search_path), [`depz_engine_probe`](#depz_engine_probe), [`depz_engines_options_t`](#depz_engines_options_t), [`depz_engines_options_init`](#depz_engines_options_init), [`depz_engines_list`](#depz_engines_list), [`depz_engines_install`](#depz_engines_install), [`depz_engines_install_from`](#depz_engines_install_from), [`depz_engines_pack`](#depz_engines_pack), [`depz_engines_verify`](#depz_engines_verify), [`depz_engines_prune`](#depz_engines_prune), [`DEPZ_MAX_REGION_SIZES`](#depz_max_region_sizes), [`depz_input_size_kind`](#depz_input_size_kind), [`depz_model_support_t`](#depz_model_support_t), [`depz_model_support`](#depz_model_support), [`depz_model_default_t`](#depz_model_default_t), [`depz_model_default`](#depz_model_default), [`depz_model_default_mono`](#depz_model_default_mono), [`DEPZ_MAX_INPUT_SIZES`](#depz_max_input_sizes), [`depz_input_sizes_t`](#depz_input_sizes_t), [`depz_model_input_sizes`](#depz_model_input_sizes), [`depz_engine_parse_slug`](#depz_engine_parse_slug), [`depz_model_is_cached`](#depz_model_is_cached), [`depz_model_download`](#depz_model_download), [`depz_model_files`](#depz_model_files), [`depz_engine_cache_status_t`](#depz_engine_cache_status_t), [`depz_engine_cache_status`](#depz_engine_cache_status), [`depz_engine_caches_clear`](#depz_engine_caches_clear), [`depz_inference`](#depz_inference), [`depz_inference_create`](#depz_inference_create), [`DEPZ_CPUS_*`](#depz_cpus_), [`depz_engine_option_t`](#depz_engine_option_t), [`depz_engine_options_t`](#depz_engine_options_t), [`depz_inference_create_with_options`](#depz_inference_create_with_options), [`depz_inference_release`](#depz_inference_release), [`depz_inference_retain`](#depz_inference_retain), [`depz_inference_info_t`](#depz_inference_info_t), [`depz_inference_info`](#depz_inference_info), [`depz_inference_infer`](#depz_inference_infer), [`depz_inference_warmup`](#depz_inference_warmup), [`depz_inference_set_intrinsics`](#depz_inference_set_intrinsics), [`depz_inference_control_set_number`](#depz_inference_control_set_number), [`depz_inference_control_set_text`](#depz_inference_control_set_text), [`depz_inference_control_get`](#depz_inference_control_get), [`depz_running_engine_info_t`](#depz_running_engine_info_t), [`depz_inference_engine_info`](#depz_inference_engine_info)
- **Extensions: an own engine (`depz/inference.h`)**: [`depz_tensor_type`](#depz_tensor_type), [`depz_tensor_t`](#depz_tensor_t), [`depz_output_alloc_fn`](#depz_output_alloc_fn), [`depz_engine_vtable_t`](#depz_engine_vtable_t), [`depz_engine_register`](#depz_engine_register), [`depz_engine_unregister`](#depz_engine_unregister), [`depz_engine_session`](#depz_engine_session), [`depz_engine_open`](#depz_engine_open), [`depz_engine_session_input_count`](#depz_engine_session_input_count), [`depz_engine_session_input`](#depz_engine_session_input), [`depz_engine_session_run`](#depz_engine_session_run), [`depz_engine_session_release`](#depz_engine_session_release), [`depz_engine_open_with_options`](#depz_engine_open_with_options), [`depz_engine_session_running_info`](#depz_engine_session_running_info), [`depz_engine_session_parallel_runs`](#depz_engine_session_parallel_runs), [`depz_engine_session_bind`](#depz_engine_session_bind), [`depz_engine_session_run_bound`](#depz_engine_session_run_bound), [`depz_engine_session_output_count`](#depz_engine_session_output_count), [`depz_engine_session_output`](#depz_engine_session_output), [`depz_engine_outputs`](#depz_engine_outputs), [`depz_engine_session_run_outputs`](#depz_engine_session_run_outputs), [`depz_engine_outputs_count`](#depz_engine_outputs_count), [`depz_engine_outputs_at`](#depz_engine_outputs_at), [`depz_engine_outputs_release`](#depz_engine_outputs_release)
- **Extensions: an own model (`depz/inference.h`)**: [`depz_model_vtable_t`](#depz_model_vtable_t), [`depz_inference_create_custom`](#depz_inference_create_custom), [`depz_prepare_options_t`](#depz_prepare_options_t), [`depz_prepare_options_init`](#depz_prepare_options_init), [`depz_prepared_t`](#depz_prepared_t), [`depz_prepare_model`](#depz_prepare_model), [`depz_check_status`](#depz_check_status), [`depz_check_options_t`](#depz_check_options_t), [`depz_check_options_init`](#depz_check_options_init), [`depz_check_item_t`](#depz_check_item_t), [`depz_check_report`](#depz_check_report), [`depz_check`](#depz_check), [`depz_check_report_count`](#depz_check_report_count), [`depz_check_report_at`](#depz_check_report_at), [`depz_check_report_json`](#depz_check_report_json), [`depz_check_report_release`](#depz_check_report_release)
- **The depth stage (`depz/depth.h`)**: [`depz_depth_stage_create`](#depz_depth_stage_create), [`depz_scale_point_t`](#depz_scale_point_t), [`depz_depth_scale_t`](#depz_depth_scale_t), [`depz_depth_stage_fit_scale`](#depz_depth_stage_fit_scale), [`depz_depth_stage_reset_scale`](#depz_depth_stage_reset_scale), [`depz_pipeline_set_roi`](#depz_pipeline_set_roi), [`depz_pipeline_clear_roi`](#depz_pipeline_clear_roi)
- **The region plan (`depz/depth.h`)**: [`depz_region_status`](#depz_region_status), [`depz_region_status_code`](#depz_region_status_code), [`depz_region_query_t`](#depz_region_query_t), [`depz_region_query_init`](#depz_region_query_init), [`depz_region_plan_t`](#depz_region_plan_t), [`depz_plan_region`](#depz_plan_region), [`depz_pipeline_disparity_to_depth`](#depz_pipeline_disparity_to_depth)
- **The standard filters (`depz/depth.h`)**: [`depz_filter`](#depz_filter), [`depz_filter_domain`](#depz_filter_domain), [`depz_filter_create`](#depz_filter_create), [`depz_filter_release`](#depz_filter_release), [`depz_filter_slugs`](#depz_filter_slugs), [`depz_filter_info`](#depz_filter_info), [`depz_filter_domain_of`](#depz_filter_domain_of), [`depz_filter_context_t`](#depz_filter_context_t), [`depz_filter_set_context`](#depz_filter_set_context), [`depz_filter_apply`](#depz_filter_apply), [`depz_filter_reset`](#depz_filter_reset), [`depz_filter_controls_count`](#depz_filter_controls_count), [`depz_filter_controls_at`](#depz_filter_controls_at), [`depz_filter_control_get`](#depz_filter_control_get), [`depz_filter_control_set_number`](#depz_filter_control_set_number), [`depz_pipeline_filter_reset`](#depz_pipeline_filter_reset)

## Conventions

DEPZ Camera SDK - C API, the base module (libdepz).

This header is a contract: declarations only. The native SDK
(depz-camera-sdk-native, include/depz/depz.h: a copy written by
scripts/export_contracts.py) implements it; the reference SDK (Python,
depz_camera_sdk) defines the behaviour. contracts/sdk/c_api.md states the
rules this header follows: naming, ABI and versions, ownership, threads,
errors, configuration, defaults, extensions.

The C API has three headers, one per library (c_api.md section 1):

```text
  depz/depz.h       libdepz            errors, context, cameras, calibration,
                                       frames, sources, the pipeline and its
                                       stages, controls, recalibration
  depz/inference.h  libdepz_inference  models, engines, inference
  depz/depth.h      libdepz_depth      the depth stage, region, depth
```

depz/depz.hpp is the header-only C++ wrapper over all three.

ABI rules, in short:
 - Every object is an opaque handle. A handle keeps what it was made from
   alive (reference counts), so handles may be released in any order.
 - Every public struct starts with uint32_t struct_size. The caller sets it
   (sizeof of its own struct). The library reads and writes only the fields
   that struct_size covers. New fields are only ever appended.
 - Input structs are filled by their depz\_\*\_init function first (it sets
   struct_size and the defaults). The \*\_init functions are static inline:
   they run with the program's sizeof, and no function of the library ever
   writes the library's sizeof into a program's struct. A field beyond the
   caller's struct_size takes its default. A struct_size too small to read,
   or an api_version above the library's: DEPZ_E_UNSUPPORTED_VERSION.
 - Enums are int32_t. Their values are append-only and never change.
 - Every function that can fail returns depz_status. Release functions
   return nothing and accept NULL.
 - Strings are UTF-8 and NUL-terminated. Strings inside structs are fixed
   arrays (nothing to free); a value longer than the array is truncated at
   a character boundary.
 - A double that is "not known" is NaN.
 - No C++ exception crosses this interface.

Not in this API (see c_api.md, "Scope"): board calibration, firmware
update, calibration writers, recording migration and .cameramodel
converters (the Python-only package depz-camera-tools).

Export of the functions: DEPZ_API (libdepz), DEPZ_INFERENCE_API
(libdepz_inference), DEPZ_DEPTH_API (libdepz_depth). A program defines none
of these. The build of a library defines DEPZ_BUILDING_DEPZ,
DEPZ_BUILDING_INFERENCE or DEPZ_BUILDING_DEPTH; DEPZ_STATIC: linked
statically (Windows: no import).

### DEPZ_API_VERSION

```c
#define DEPZ_API_VERSION 1
```

Bumped only on an incompatible change of this interface (c_api.md).

## Status codes

### depz_status

```c
typedef int32_t depz_status;
```

### depz_status_code

```c
enum depz_status_code {
  DEPZ_OK = 0,
  /* BEGIN errors.json */
  DEPZ_E_ABORTED = 1,
  DEPZ_E_DOWNLOAD_FAILED = 2,
  DEPZ_E_LEGACY_CAMERA = 3,
  DEPZ_E_INVALID_SERIAL = 4,
  DEPZ_E_UNRECOGNISED_CAMERA = 5,
  DEPZ_E_CAMERA_NOT_FOUND = 6,
  DEPZ_E_CAMERA_BUSY = 7,
  DEPZ_E_CAMERA_PERMISSION_DENIED = 8,
  DEPZ_E_NO_CALIBRATION = 9,
  DEPZ_E_UNSUPPORTED_SCHEME = 10,
  DEPZ_E_UNKNOWN_CAMERA_FAMILY = 11,
  DEPZ_E_USB_BANDWIDTH = 12,
  DEPZ_E_NO_FRAMES = 13,
  DEPZ_E_CAPTURE_STOPPED = 14,
  DEPZ_E_RECORDING_NEEDS_MIGRATION = 15,
  DEPZ_E_RECALIBRATION_DEFERRED = 16,
  DEPZ_E_MODEL_NEEDS_STEREO = 17,
  DEPZ_E_RECORDING_UNSUPPORTED = 18,
  DEPZ_E_MODEL_NOT_OFFERED = 19,
  DEPZ_E_MODE_NOT_OFFERED = 20,
  DEPZ_E_CALIBRATION_MALFORMED = 21,
  DEPZ_E_CALIBRATION_WEB = 22,
  DEPZ_E_FLASH_DEVICE = 23,
  DEPZ_E_FIRMWARE_IMAGE = 24,
  DEPZ_E_FLASH_ABORTED = 25,
  DEPZ_E_UNAVAILABLE = 26,
  DEPZ_E_UNSUPPORTED_PLATFORM = 27,
  DEPZ_E_INVALID_ARGUMENT = 28,
  DEPZ_E_NOT_FOUND = 29,
  DEPZ_E_IO_ERROR = 30,
  DEPZ_E_TIMEOUT = 31,
  DEPZ_E_INTERNAL = 32,
  DEPZ_E_INVALID_STATE = 33,
  DEPZ_E_BUSY = 34,
  DEPZ_E_NOT_IMPLEMENTED = 35,
  DEPZ_E_UNSUPPORTED_VERSION = 36,
  DEPZ_E_END_OF_STREAM = 37,
  DEPZ_E_ENGINE_BUILD_FAILED = 38,
  DEPZ_E_INVALID_DATA = 39,
  DEPZ_E_CALIBRATION_FAILED = 40,
  DEPZ_E_ENGINE_WRONG_DEVICE = 41,
  DEPZ_E_ENGINE_DEVICE_LOST = 42,
  DEPZ_E_ENGINE_STALLED = 43,
  DEPZ_E_ENGINE_OUT_OF_MEMORY = 44
  /* END errors.json */
};
```

0 = DEPZ_OK, then the codes of contracts/errors.json in file order: value =
position in the file + 1. The values are frozen: errors.json only ever
appends. GENERATED by scripts/export_contracts.py from errors.json (the block
between the markers); a cancelled call is DEPZ_E_ABORTED.

### depz_status_name

```c
DEPZ_API const char *depz_status_name(depz_status s);
```

The code's name as in errors.json ("camera_not_found"; "ok" for DEPZ_OK);
a static string. An unknown value gives "unknown".

### depz_version

```c
DEPZ_API const char *depz_version(void);
```

The library's release version as PEP 440 writes it ("0.3.0", "0.3.0rc1";
c_api.md section 3, the version pattern); a static string.

### depz_error_t

```c
typedef struct {
  uint32_t struct_size;
  depz_status code;          /* DEPZ_OK when this thread had no failure yet */
  char message[256];
} depz_error_t;
```

The last failure of a call on THIS thread. message: a short English line
for logs. It may name the command or setting that fixes it (an install
command, a proxy, a folder); it never carries secrets (a proxy's password
is hidden). A product's UI words its own text from the code and details.

### depz_last_error

```c
DEPZ_API depz_status depz_last_error(depz_error_t *out);
```

See [`depz_error_t`](#depz_error_t).

### depz_last_error_details

```c
DEPZ_API depz_status depz_last_error_details(char *buf, size_t cap, size_t *needed);
```

The details of that failure as a JSON object ("{}" when none). Copies at
most cap bytes with the NUL; \*needed = the full size with the NUL. A buffer
that is too small gives DEPZ_E_INVALID_ARGUMENT (and \*needed).

### depz_last_error_message

```c
DEPZ_API depz_status depz_last_error_message(char *buf, size_t cap, size_t *needed);
```

The message of that failure whole (depz_error_t.message is cut to 255
bytes at a UTF-8 character boundary; "" when none). Copies at most cap
bytes with the NUL; \*needed = the full size with the NUL. A buffer that is
too small gives DEPZ_E_INVALID_ARGUMENT (and \*needed).

## Callbacks

**Progress of what takes time (contracts/sdk/progress.json: the words and the rules).**

What a start or an install does now, as events. The steps come in this order; one that is not
needed (a cached model's download, a recording's camera) is not told.

### depz_progress_step

```c
typedef int32_t depz_progress_step;
enum {
  DEPZ_PROGRESS_STEP_CAMERA = 0,      /* depz_pipeline_start opens the source; name: the camera's serial */
  DEPZ_PROGRESS_STEP_DOWNLOAD = 1,    /* a model's files; name: the file */
  DEPZ_PROGRESS_STEP_PREPARE = 2,     /* the model on its engine; name: the engine's slug */
  DEPZ_PROGRESS_STEP_PICTURE = 3,     /* waiting for a pipeline's first frame */
  DEPZ_PROGRESS_STEP_ENGINES = 4      /* an engine pack's files; name: the component */
};
```

### depz_progress_state

```c
typedef int32_t depz_progress_state;
enum {
  DEPZ_PROGRESS_BEGIN = 0,
  DEPZ_PROGRESS_GOING = 1,       /* at least once a second until the step is over */
  DEPZ_PROGRESS_END = 2,         /* the step did what it is for */
  DEPZ_PROGRESS_STOPPED = 3      /* it did not: it failed, and the call says why (or goes on with
                                    another engine: the next step begins). Not told to the function
                                    that cancelled it */
};
```

### depz_progress_detail

```c
typedef int32_t depz_progress_detail;
enum {
  DEPZ_PROGRESS_DETAIL_NONE = 0,
  DEPZ_PROGRESS_DETAIL_WAITING_FOR_OTHER = 1,  /* another program downloads or installs the same */
  DEPZ_PROGRESS_DETAIL_CHECKING = 2,    /* the size and the hash of what is there */
  DEPZ_PROGRESS_DETAIL_UNPACKING = 3,
  DEPZ_PROGRESS_DETAIL_BUILDING = 4,    /* TensorRT makes the model's plan: minutes, once per model, size and GPU */
  DEPZ_PROGRESS_DETAIL_WARMUP = 5,      /* the engine's first run, in depz_pipeline_start */
  DEPZ_PROGRESS_DETAIL_STARTING_AGAIN = 6  /* the camera: one eye sent no picture, its stream is started again */
};
```

What the step is doing, when that is not its plain work.

### depz_progress_event_t

```c
typedef struct {
  uint32_t struct_size;
  depz_progress_step step;
  depz_progress_state state;
  depz_progress_detail detail;
  const char *name;              /* UTF-8, never NULL ("" when there is none); valid during the call */
  int32_t item, items;           /* which of how many files this is about, from 1; 1 and 1 for one thing */
  int64_t done, total;           /* bytes of this file */
  double bytes_per_s;            /* over the last 5 seconds; known after 3 seconds of bytes */
  double seconds_left;           /* only while bytes arrive */
  double quiet_s;                /* how long no byte has come, while some are awaited */
  double elapsed_s;              /* since the step began */
  double earlier_s;              /* PREPARE: how long the same took here before (engine, model, built or not) */
  int32_t earlier_other_model;   /* 1: earlier_s is another model's on this engine, this one was never prepared here */
} depz_progress_event_t;
```

A number that is not known is -1. Nothing in it is a guess: seconds_left is what is left of the
bytes at the speed of the last seconds; the other steps have what they took before (earlier_s),
which is no promise.

### depz_progress_event_fn

```c
typedef int32_t (*depz_progress_event_fn)(void *user, const depz_progress_event_t *event);
```

Called on the thread of the blocking call, inside it, never from another one: at every begin,
change of the detail or the file, end, and up to 5 times a second between them. Return 0 to go on;
any other value cancels the call (DEPZ_E_ABORTED), and that call does not call the function again. It
must not throw a C++ exception (as no callback here; depz.hpp's wrappers catch the program's).
What it returns at DEPZ_PROGRESS_END and DEPZ_PROGRESS_STOPPED is not looked at: that work is over.
Every step asks at least once a second, whatever it waits for (but not while a program's own source
opens: that runs on the caller's thread).
Who gets the events of a call: the function given to the call, else the context's
(depz_context_set_progress). With neither the call works on its own thread alone and asks nobody.

### depz_progress_print

```c
DEPZ_API int32_t depz_progress_print(void *user, const depz_progress_event_t *event);
```

Shows the events to a person on standard error; a depz_progress_event_fn. user: the depz_context
whose depz_config_t.progress says how, or NULL (as DEPZ_PROGRESS_MODE_AUTO). Always returns 0. The library
calls it only where a program gives it, so a program without it prints nothing:

```text
  depz_context_set_progress(ctx, depz_progress_print, ctx);
```

DEPZ_PROGRESS_MODE_AUTO: one line of a terminal, written over at most 5 times a second, for a step that takes
more than a second; a terminal that cannot (TERM=dumb): as DEPZ_PROGRESS_MODE_PLAIN; standard error is no
terminal: nothing. event NULL: ends the line that stands in the terminal, if one does. For a function that shows
the events with it and cancels by itself: no event comes after that, and the next text belongs on a line of its own.

### depz_log_level

```c
typedef int32_t depz_log_level;
enum { DEPZ_LOG_DEBUG = 10, DEPZ_LOG_INFO = 20, DEPZ_LOG_WARNING = 30, DEPZ_LOG_ERROR = 40 };
```

Log levels: the values of Python's logging.

### depz_log_fn

```c
typedef void (*depz_log_fn)(void *user, depz_log_level level, const char *logger, const char *msg);
```

The log handler: the ONLY callback that may come from any thread, also
from the SDK's own threads. It must be thread-safe and must not call back
into the SDK. It gets the records at or above the context's log_level (a
NULL handler: the library is silent; it never writes to stderr or a file).
logger: the reference's module path ("depz_camera_sdk.sources.camera_source",
"depz_camera_sdk_inference.engines.onnx", ...: contracts/sdk/c_api.md
section 7), so a host files them as it files the reference's; msg: one
English line for logs, never for people. Both strings are valid only
during the call.

## Context and configuration

### depz_switch

```c
typedef int32_t depz_switch;
enum { DEPZ_SWITCH_DEFAULT = 0, DEPZ_SWITCH_ON = 1, DEPZ_SWITCH_OFF = 2 };
```

A switch: zero is never "off" by accident.

### depz_recal_mode

```c
typedef int32_t depz_recal_mode;
enum {
  DEPZ_RECAL_AUTO = 0,        /* continuous for a live camera, off for a recording */
  DEPZ_RECAL_OFF = 1,         /* keep the stored correction in force; change or store nothing;
                                 only watch (status misalignment, every few seconds) */
  DEPZ_RECAL_MANUAL = 2,      /* measure; correct only on depz_recal_trigger */
  DEPZ_RECAL_CONTINUOUS = 3   /* measure and correct */
};
```

Recalibration modes.

### depz_linux_backend

```c
typedef int32_t depz_linux_backend;
enum {
  DEPZ_LINUX_BACKEND_V4L2 = 0,  /* the uvcvideo driver's video nodes (the default) */
  DEPZ_LINUX_BACKEND_USBFS = 1  /* the USB device itself (/dev/bus/usb/BBB/DDD) with the SDK's
                                   own UVC code; read only: nothing is written into a camera,
                                   no stored correction is read or written */
};
```

How the SDK reaches cameras on Linux (other systems ignore it). Python:
Settings.linux_backend.

### DEPZ_TERM_*

```c
enum {
  DEPZ_TERM_PITCH = 1, DEPZ_TERM_ROLL = 2, DEPZ_TERM_YAW = 4, DEPZ_TERM_TY = 8
};
```

The terms of a correction (bits).

### depz_progress_mode

```c
typedef int32_t depz_progress_mode;
enum {
  DEPZ_PROGRESS_MODE_AUTO = 0,        /* on a terminal: one line, written over */
  DEPZ_PROGRESS_MODE_OFF = 1,         /* nothing */
  DEPZ_PROGRESS_MODE_PLAIN = 2,       /* whole lines, one every 10 s, terminal or not */
  DEPZ_PROGRESS_MODE_JSON = 3         /* every event as a line of JSON ("schema": "depz.start/1"), terminal
                                    or not; a step's going once a second */
};
```

What depz_progress_print shows (callbacks.h).

### depz_config_t

```c
typedef struct {
  uint32_t struct_size;
  uint32_t api_version;          /* = DEPZ_API_VERSION the caller was built with */
  const char *cache_dir;         /* models, engine caches; NULL: the platform default */
  const char *data_dir;          /* what this computer keeps of the cameras: base calibrations
                                    (calibrations/) and corrections (corrections/), which may
                                    exist nowhere else; emptying the cache does not delete it;
                                    made absolute as cache_dir; NULL: $XDG_DATA_HOME/depz (absolute
                                    only), else .local/share/depz in the home folder;
                                    Library/Application Support/depz in it (macOS, iOS);
                                    %LOCALAPPDATA%\depz (Windows). An Android app gives its files
                                    folder: a process there has no home folder */
  depz_switch calibration_web;   /* use the calibration website; DEPZ_SWITCH_OFF: nothing is read
                                    from it or sent to it, neither a base calibration nor a
                                    correction; default on (DEPZ_CALIBRATION_WEB) */
  const char *calibration_web_url; /* its address (http or https); NULL: https://depz.ai; empty or
                                    not such an address: DEPZ_E_INVALID_ARGUMENT, also while the
                                    switch is off (DEPZ_CALIBRATION_WEB_URL) */
  double calibration_web_timeout_s; /* the longest one request to it takes, all of it (the name
                                    lookup, the connection, the answer), and the longest one
                                    depz_scan_cameras or depz_find_camera waits for it; above 0;
                                    default 2 (DEPZ_CALIBRATION_WEB_TIMEOUT_S) */
  depz_switch calibration_cache; /* keep a base calibration that came from the camera's first
                                    pictures or the website on this computer (data folder, calibrations/)
                                    and read it there; default on (DEPZ_CALIBRATION_CACHE) */
  depz_switch correction_local_copy; /* keep the camera's correction on this computer too (data
                                    folder, corrections/), read when the camera holds none; default on
                                    (DEPZ_CORRECTION_LOCAL_COPY) */
  depz_switch correction_store;  /* read and write the correction in the camera; default on
                                    (DEPZ_CORRECTION_STORE) */
  depz_recal_mode recalibration; /* what DEPZ_RECAL_AUTO of a pipeline means; default
                                    DEPZ_RECAL_AUTO (DEPZ_RECALIBRATION) */
  uint32_t recalibration_held_terms; /* DEPZ_TERM_* bits auto-recalibration may not change
                                        by default; 0: none held (DEPZ_RECALIBRATION_TERMS) */
  depz_log_level log_level;      /* the least level handed to log; default DEPZ_LOG_WARNING */
  depz_log_fn log;               /* NULL: no log handler (silent) */
  void *log_user;
  /* Appended (struct_size). How the SDK reaches cameras on Linux; default
   * DEPZ_LINUX_BACKEND_V4L2 (DEPZ_LINUX_BACKEND: v4l2 / usbfs, any letter case;
   * empty: v4l2; another value: depz_config_from_env DEPZ_E_INVALID_ARGUMENT). */
  depz_linux_backend linux_backend;
  /* Time a live camera's frames by the camera's own clock (depz_frame_timing's time_source
   * "device_clock"); DEPZ_SWITCH_OFF: every frame by its arrival, with a larger uncertainty.
   * Default: on on Linux; on Windows and macOS, where the clock is read by command beside the
   * stream, on for some camera families only: on macOS for the Clarity, about 80 % of whose frames
   * have the camera's time, the others say "arrival" (docs/guide.md). DEPZ_CAMERA_CLOCK: off / none / 0:
   * off; empty: the default; anything else: on. */
  depz_switch camera_clock;
  /* How depz_progress_print shows the progress of this context's calls; default DEPZ_PROGRESS_MODE_AUTO
   * (DEPZ_PROGRESS: auto / off / plain / json, any letter case; none / 0: off; empty: auto; another
   * value: depz_config_from_env DEPZ_E_INVALID_ARGUMENT). */
  depz_progress_mode progress;
} depz_config_t;
```

Everything the base would otherwise take from the environment. The library
reads no DEPZ\_\* variable by itself: depz_config_from_env does, when asked.
The engines' settings are depz_inference_config_t (depz/inference.h).

### depz_config_init

```c
static inline void depz_config_init(depz_config_t *cfg) {
  memset(cfg, 0, sizeof *cfg);
  cfg->struct_size = (uint32_t)sizeof *cfg;
  cfg->api_version = DEPZ_API_VERSION;
  cfg->calibration_web_timeout_s = 2.0;
  cfg->correction_store = DEPZ_SWITCH_DEFAULT;
  cfg->recalibration = DEPZ_RECAL_AUTO;
  cfg->log_level = DEPZ_LOG_WARNING;
}
```

Sets struct_size, api_version and every default. Inline, as every \*\_init:
compiled into the program with the program's sizeof (c_api.md section 3).

### depz_config_from_env

```c
DEPZ_API depz_status depz_config_from_env(depz_config_t *inout);
```

Overwrites the fields of \*inout whose DEPZ\_\* variable is set (contracts/
settings.json). DEPZ_E_INVALID_ARGUMENT, \*inout as it was: a value the field refuses, or
DEPZ_CALIBRATION_API set to anything (removed in 0.8: DEPZ_CALIBRATION_WEB and
DEPZ_CALIBRATION_WEB_URL). Strings it sets point into the process environment or into
static storage of the library: valid until the context is created.

### depz_context

```c
typedef struct depz_context depz_context;
```

### depz_context_create

```c
DEPZ_API depz_status depz_context_create(const depz_config_t *cfg, depz_context **out);
```

cfg->api_version above the library's DEPZ_API_VERSION:
DEPZ_E_UNSUPPORTED_VERSION. The context copies cfg. cfg NULL: the defaults of
depz_config_init. A NULL config ignores the environment; use depz_config_from_env
to honour DEPZ\_\*.

### depz_context_release

```c
DEPZ_API void depz_context_release(depz_context *ctx);
```

Gives the caller's hold on the context back. What was made from it (cameras, pipelines) and a
depz_camera_event_wait under way keep it, and may still call the config's log: log and log_user
must live until the last of them is gone, not only until this returns.

### depz_context_set_progress

```c
DEPZ_API depz_status depz_context_set_progress(depz_context *ctx, depz_progress_event_fn fn, void *user);
```

Who is told what this context's blocking calls do (callbacks.h): depz_model_download,
depz_inference_create, depz_pipeline_start when the call is given no function of its own, and the
first depz_pipeline_get or depz_pipeline_wait_photo of a pipeline (DEPZ_PROGRESS_STEP_PICTURE, until its
first frame; a cancel ends that call with DEPZ_E_ABORTED, the pipeline runs on; no event of that
pipeline comes after). With depz_progress_print there is none for a pipeline whose start was given a
function that heard of its steps and did not call depz_progress_print with this context itself: that
program shows them in its own way. fn NULL: nobody. A call under way keeps the function it began with: user must live until those
calls have returned. depz_progress_print when nothing would be shown (its mode, no terminal) is the
same as NULL and costs nothing.

### depz_context_cache_dir

```c
DEPZ_API depz_status depz_context_cache_dir(const depz_context *ctx, char *buf, size_t cap, size_t *needed);
```

The context's cache root (models: &lt;root>/models; the engines' caches), resolved
when the context was made as the reference's get_cache_dir: cache_dir made
absolute (~ expanded, against the working directory then), else the
platform's per-user cache folder: $XDG_CACHE_HOME/depz (absolute only), else
.cache/depz in the home folder; Library/Caches/depz in it (macOS);
%LOCALAPPDATA%\depz\Cache, else AppData\Local\depz\Cache in it (Windows). Text rule (buf, cap, needed). Nothing is
created. Python: depz_camera_sdk.cache_dir.get_cache_dir.

### depz_host_clock_ns

```c
DEPZ_API int64_t depz_host_clock_ns(void);
```

The host clock FrameTiming is on (ns). Python: host_clock_ns().

### depz_recal_profile

```c
typedef int32_t depz_recal_profile;
```

The single-board computer this is (contracts/boards.json: the first entry
whose match hits - a file that exists, a text in /proc/device-tree/model or
in /proc/device-tree/compatible) and the recalibration profile it runs by
default (the entry's recalibration_profile; normal without one). Read when
asked; never fails but for a bad out. Python: system_info().board,
.recalibration_profile; RecalibrationConfig.profile's default.

### depz_board_info_t

```c
typedef struct {
  uint32_t struct_size;
  char board[24];                /* the entry's id ("rpi4", "rk3588", "jetson"); "" for none */
  depz_recal_profile recalibration_profile;  /* DEPZ_PROFILE_NORMAL or _LIGHT */
} depz_board_info_t;
```

See [`depz_recal_profile`](#depz_recal_profile).

### depz_board_info

```c
DEPZ_API depz_status depz_board_info(depz_board_info_t *out);
```

See [`depz_recal_profile`](#depz_recal_profile).

## Cameras: identity is the serial

### depz_camera_state

```c
typedef int32_t depz_camera_state;
enum {
  DEPZ_CAMERA_USABLE = 0,        /* the SDK opens it */
  DEPZ_CAMERA_NEEDS_UPDATE = 1,  /* old firmware (legacy_camera): usable after an update */
  DEPZ_CAMERA_UNUSABLE = 2,      /* no update helps; code says why */
  DEPZ_CAMERA_BUSY = 3           /* another program writes it now (its write lock is held; code
                                  * camera_busy): nothing of it was read; look again later */
};
```

A camera's serial and name fields (here, in depz_attached_camera_t,
depz_camera_info_t and depz_source_info_t) hold the longest value the
contract allows, with the NUL: a name is a USB string, at most 126 UTF-16
units (a name with a packed calibration word uses non-ASCII letters: up to 3
UTF-8 bytes each), so name[384]; a serial is a serial word of at most 32
characters, or a name's word "&lt;serial>-&lt;F>-&lt;N>-&lt;V>-&lt;crc>", so serial[64]. A
value that does not fit is never cut: the call that would write it fails
with DEPZ_E_INVALID_DATA (details: the field, its size and the value's).

### depz_camera_status_t

```c
typedef struct {
  uint32_t struct_size;
  char serial[64];               /* "" for a unit that shows none */
  char name[384];                /* "DEPZ Varius"; "" when it names none */
  depz_camera_state state;
  depz_status code;              /* DEPZ_OK for a usable camera, else why not */
} depz_camera_status_t;
```

One attached camera and what it can be used for. Python: CameraStatus.

### depz_camera

```c
typedef struct depz_camera depz_camera;
```

A resolved camera: identity, capture modes, calibration. A value: holds no
device open. Python: CameraInfo.

### depz_camera_list

```c
typedef struct depz_camera_list depz_camera_list;
```

What depz_scan_cameras found: a snapshot.

### depz_scan_options_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t web;  /* 1 (default): the web when the configuration allows
                   (calibration_web); 0: no network at all for this call, the
                   calibration from the camera alone */
} depz_scan_options_t;
```

How depz_scan_cameras_with_options / depz_find_camera_with_options read
each camera. Python: scan_cameras(web=...), find_camera(serial, web=...).

### depz_scan_options_init

```c
static inline void depz_scan_options_init(depz_scan_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
  o->web = 1;
}
```

### depz_scan_cameras

```c
DEPZ_API depz_status depz_scan_cameras(depz_context *ctx, depz_camera_list **out);
```

Every attached DEPZ camera, in the order the system lists them. Reads each
camera (name, flash; the web when the configuration allows). \_with_options:
the same with depz_scan_options_t (NULL: the defaults, as depz_scan_cameras).

### depz_scan_cameras_with_options

```c
DEPZ_API depz_status depz_scan_cameras_with_options(depz_context *ctx, const depz_scan_options_t *options,
                                                    depz_camera_list **out);
```

See [`depz_scan_cameras`](#depz_scan_cameras).

### depz_camera_list_count

```c
DEPZ_API depz_status depz_camera_list_count(const depz_camera_list *l, size_t *n);
```

See [`depz_scan_cameras`](#depz_scan_cameras).

### depz_camera_list_status

```c
DEPZ_API depz_status depz_camera_list_status(const depz_camera_list *l, size_t i,
                                             depz_camera_status_t *out);
```

See [`depz_scan_cameras`](#depz_scan_cameras).

### depz_camera_list_camera

```c
DEPZ_API depz_status depz_camera_list_camera(const depz_camera_list *l, size_t i, depz_camera **out);
```

The resolved camera of entry i; the code of the entry when it is not usable.

### depz_camera_list_release

```c
DEPZ_API void depz_camera_list_release(depz_camera_list *l);
```

See [`depz_camera_list_camera`](#depz_camera_list_camera).

### depz_attached_camera_t

```c
typedef struct {
  uint32_t struct_size;
  char name[384];                /* as its USB descriptor gives it ("DEPZ Minima"); "" none */
  char serial[64];               /* as its USB descriptor gives it; "" none */
  char device[384];              /* the system's name of its capture device, for people
                                    (Linux /dev/videoN; Windows the DirectShow name;
                                    macOS the AVFoundation index) */
  char os_id[416];               /* the system's id of it (Linux /dev/videoN; Windows
                                    "<index>\x1f<n-th of the name>\x1f<name>"; macOS
                                    "<index>:none") */
  int32_t accessible;            /* Linux: this user may open it (1) or not (0);
                                    -1 where the system does not tell without opening;
                                    1 for a camera the program added */
  int32_t app_provided;          /* 1: the program handed the library this camera's usbfs
                                    descriptor (depz_usb_device_add); 0: the system lists it */
} depz_attached_camera_t;
```

The attached DEPZ cameras as the system lists them, then the cameras the
program added (depz_usb_device_add) in the order they were added, found
WITHOUT opening or reading any (no flash, no web): enumeration and USB
descriptors alone. Whether the SDK can use one is depz_scan_cameras's answer.
Python: system_info(list_cameras=True).cameras (AttachedCamera). A system the
library cannot list yet gives an empty list. macOS tells a process of a camera
that came, left or restarted on the main thread's run loop alone: a listing or
scan called on the main thread lets it in; a program that lists on other threads
runs that loop itself (an app with windows does), else it keeps seeing the
cameras of its start.

### depz_attached_list

```c
typedef struct depz_attached_list depz_attached_list;
```

See [`depz_attached_camera_t`](#depz_attached_camera_t).

### depz_list_cameras

```c
DEPZ_API depz_status depz_list_cameras(depz_context *ctx, depz_attached_list **out);
```

See [`depz_attached_camera_t`](#depz_attached_camera_t).

### depz_attached_list_count

```c
DEPZ_API depz_status depz_attached_list_count(const depz_attached_list *l, size_t *n);
```

See [`depz_attached_camera_t`](#depz_attached_camera_t).

### depz_attached_list_at

```c
DEPZ_API depz_status depz_attached_list_at(const depz_attached_list *l, size_t i,
                                           depz_attached_camera_t *out);
```

See [`depz_attached_camera_t`](#depz_attached_camera_t).

### depz_attached_list_release

```c
DEPZ_API void depz_attached_list_release(depz_attached_list *l);
```

See [`depz_attached_camera_t`](#depz_attached_camera_t).

### depz_find_camera

```c
DEPZ_API depz_status depz_find_camera(depz_context *ctx, const char *serial, depz_camera **out);
```

The attached camera with this serial (letter case ignored), freshly
resolved; NULL: the first usable one. Not found: DEPZ_E_CAMERA_NOT_FOUND
(never a NULL handle with DEPZ_OK). \_with_options: the same with
depz_scan_options_t (NULL: the defaults, as depz_find_camera).

### depz_find_camera_with_options

```c
DEPZ_API depz_status depz_find_camera_with_options(depz_context *ctx, const char *serial,
                                                   const depz_scan_options_t *options, depz_camera **out);
```

See [`depz_find_camera`](#depz_find_camera).

### depz_camera_from_usb_fd

```c
DEPZ_API depz_status depz_camera_from_usb_fd(depz_context *ctx, int32_t usb_fd, const depz_scan_options_t *options,
                                             depz_camera **out);
```

The camera behind a usbfs descriptor the program opened (Android: the fd of a
UsbDeviceConnection, UsbDeviceConnection.getFileDescriptor(); Linux:
open("/dev/bus/usb/BBB/DDD", O_RDWR)), freshly resolved as depz_find_camera
resolves one. The library works on a duplicate of usb_fd (F_DUPFD_CLOEXEC):
the caller may close its own at once. The camera's sources and controls reach
it through that duplicate, with the SDK's own UVC code (no uvcvideo, no V4L2),
for as long as the camera or anything opened on it lives. READ ONLY: nothing
is written into the camera (no stored correction: its sources keep none).
usb_fd < 0, not an open descriptor, or not a usbfs node:
DEPZ_E_INVALID_ARGUMENT (details: usb_fd); a USB device that is not a DEPZ
camera: DEPZ_E_UNRECOGNISED_CAMERA; another system than Linux / Android:
DEPZ_E_UNSUPPORTED_PLATFORM. options: as depz_find_camera_with_options (NULL:
the defaults). Python: find_camera(usb_fd=...).

### depz_camera_on_usb_port

```c
DEPZ_API depz_status depz_camera_on_usb_port(depz_context *ctx, const char *usb_port, const char *camera_model_id,
                                             depz_camera **out);
```

The camera on the USB port usb_port, as a camera of the catalog's model
camera_model_id (depz_camera_model_t.id: "v_BC6C"), whatever its firmware calls
it: a camera with no DEPZ serial yet (a unit on its factory firmware) or no
calibration yet (fresh from the flash), which depz_find_camera refuses. For the
programs that make cameras: its frames only (depz_source_create_camera). The
port as the system names the USB device (Linux: its sysfs name, "3-3.3";
Windows: the first location path, "PCIROOT(0)#PCI(1400)#USBROOT(0)#USB(3)";
macOS: the locationID "0x%08x"). Any capture device on the port is found (Linux:
a UVC capture node of the USB device; Windows: a DirectShow video input of it;
macOS: an AVFoundation device whose uniqueID carries the locationID), whatever
its firmware calls it; Linux's usbfs backend only finds a camera the library
lists (a DEPZ camera, an old one). Nothing is read from or written
into the camera (no stored correction). The model gives its capture modes,
controls and the turn of its eyes: depz_camera_info gives serial "", the
device's name, the model's camera_family, eye_rotations_deg, eyes_swapped and is_stereo, the
firmware number when the name carries one (has_firmware; it counts for the turn), and no
calibration (the other has\_\* 0); the camera has no base calibration (a pipeline cannot run
on it). A source of it finds its device again by the port at every open. Errors:
usb_port NULL, empty or white space only: DEPZ_E_INVALID_ARGUMENT (details:
usb_port); camera_model_id NULL or no model of the catalog:
DEPZ_E_INVALID_ARGUMENT (details: camera_model); no capture device on the port:
DEPZ_E_CAMERA_NOT_FOUND (details: usb_port). Python: camera_on_usb_port(usb_port,
camera_model): a CameraModel of the catalog, its id given here.

### depz_usb_device_add

```c
DEPZ_API depz_status depz_usb_device_add(depz_context *ctx, int32_t usb_fd, depz_attached_camera_t *out);
```

App-provided cameras (docs/architecture/app-usb-cameras.md): a program that
cannot list the system's cameras (an Android app) hands the library the usbfs
descriptors it opened. They belong to the process, not to ctx: every context
lists the same ones, those made later too, and they stay when ctx is released,
until they are removed or unplugged or the process ends. From then on depz_list_cameras, depz_scan_cameras and
depz_find_camera list them after the system's cameras, in the order they were
added, and read them through usbfs, read only (as depz_camera_from_usb_fd). A
camera is named by its serial: a device whose serial cannot be read is never
added. The library keeps a duplicate of usb_fd (F_DUPFD_CLOEXEC; the caller may
close its own at once). One device per serial: the same device added again
replaces the earlier duplicate (no event); the same serial at another device
node replaces the earlier entry (DETACHED, then ATTACHED). An old camera
(legacy_camera) is added: depz_scan_cameras says it needs an update. out: the
camera as depz_list_cameras shows it (app_provided 1). Errors, each keeping no
descriptor: DEPZ_E_INVALID_ARGUMENT (not an open usbfs descriptor; details:
usb_fd), DEPZ_E_UNRECOGNISED_CAMERA (not a DEPZ camera, or no serial to read),
DEPZ_E_INVALID_SERIAL, DEPZ_E_CAMERA_PERMISSION_DENIED, DEPZ_E_CAMERA_NOT_FOUND
(the device is gone), DEPZ_E_UNSUPPORTED_PLATFORM (not Linux or Android).
Python: add_usb_device(usb_fd).

### depz_usb_device_remove

```c
DEPZ_API depz_status depz_usb_device_remove(depz_context *ctx, const char *serial, int32_t *removed);
```

Forget an app-provided camera by its serial (letter case ignored): \*removed 1,
and a DETACHED event; 0 when no such camera was added. Cameras already resolved
from it keep the descriptor until they are released. Python:
remove_usb_device(serial or AttachedCamera).

### depz_camera_event_kind

```c
typedef int32_t depz_camera_event_kind;
enum {
  DEPZ_CAMERA_EVENT_ATTACHED = 1,  /* it entered the set of cameras the library lists */
  DEPZ_CAMERA_EVENT_DETACHED = 2   /* it left it: removed, replaced, or unplugged */
};
```

A camera that came or went. Python: CameraEventKind (its value: "attached",
"detached").

### depz_camera_event_t

```c
typedef struct {
  uint32_t struct_size;
  depz_camera_event_kind kind;
  char camera_name[384];
  char camera_serial[64];
  char camera_device[384];
  char camera_os_id[416];
  int32_t camera_accessible;
  int32_t camera_app_provided;
} depz_camera_event_t;
```

Python: CameraEvent. camera\_\*: the camera as depz_list_cameras shows (showed) it,
depz_attached_camera_t's fields flattened (a struct embeds no other: c_api.md
section 3); camera_serial is always set.

### depz_camera_event_wait

```c
DEPZ_API depz_status depz_camera_event_wait(depz_context *ctx, int32_t wait_ms, depz_camera_event_t *out);
```

The context's next camera event, waiting up to wait_ms (-1: no limit; 0: only
what is there). Nothing within the time: DEPZ_E_TIMEOUT. Pull: the library
never calls the program (c_api.md section 5.2). The events are the process's:
- a context's first wait starts it behind the newest event that any context has
   taken, so the events nobody took yet are its first, also older ones than the
   context itself;
- from that wait on it gets every event once, whoever else takes it too: two
   contexts that wait both get all of them.
So with one consumer in the process, a program that goes on with a new context
(new settings) gets no event twice and loses none. With several, a new context
does not get what another one has taken already: list the cameras after the
change (depz_list_cameras). One consumer per context at a time. While it waits, the
app-provided cameras that are gone (the descriptor answers ENODEV) are noticed
within 1 s; they are also noticed at the next list or scan. The newest 64
events are kept; older ones that a context has not taken are lost to it (a
warning on depz_camera_sdk.cameras.app_devices says how many). Events cover the
app-provided cameras; the system's cameras are polled with
depz_scan_cameras. Python: wait_camera_event(timeout), None where this gives
DEPZ_E_TIMEOUT.

### depz_camera_release

```c
DEPZ_API void depz_camera_release(depz_camera *c);
```

### depz_calibration_source

```c
typedef int32_t depz_calibration_source;
enum {
  DEPZ_CALIBRATION_SOURCE_NONE = 0,   /* not known (Python None) */
  DEPZ_CALIBRATION_SOURCE_NAME = 1,   /* the word in the camera's USB name (schemes 5 and 8) */
  DEPZ_CALIBRATION_SOURCE_FLASH = 2,  /* the camera's flash record (schemes 51, 81, 30, ...) */
  DEPZ_CALIBRATION_SOURCE_WEB = 3,    /* the website, by serial and calibration number */
  DEPZ_CALIBRATION_SOURCE_FRAMES = 4, /* the camera's first pictures (a Varius from
                                         firmware 8 on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on) */
  DEPZ_CALIBRATION_SOURCE_CACHE = 5   /* this computer's copy of what FRAMES or WEB gave before
                                         (depz_config_t.calibration_cache) */
};
```

Where a camera's calibration was read from. Python: CalibrationSource (its value:
"name", "flash", "web", "frames", "cache").

### depz_camera_info_t

```c
typedef struct {
  uint32_t struct_size;
  char serial[64];
  char name[384];
  char camera_family[16];        /* "varius", "minima", "clarity", "odin", "odin_mini" */
  int32_t eye_rotations_deg[2];  /* the left and the right eye's turn: 0, 90, -90 (a Varius V), by the
                                    camera's model and its firmware */
  int32_t eyes_swapped;          /* 1: the left eye in the frame's right half (Ultra Short Varius V) */
  int32_t is_stereo;
  /* appended: the camera's stored calibration (Python: CameraInfo.firmware,
   * calibration_number, calibration_scheme, calibration_crc, calibration_source).
   * Not known (a build without the calibration part; the reference's camera record
   * that came from a recording): has_* 0, calibration_crc "", calibration_source
   * DEPZ_CALIBRATION_SOURCE_NONE. */
  int32_t has_firmware;
  int32_t firmware;              /* F of the name's "<serial>-<F>-<N>-<V>" */
  int32_t has_calibration_number;
  int32_t calibration_number;    /* N: 1 the factory's, then counting up */
  int32_t has_calibration_scheme;
  int32_t calibration_scheme;    /* V: 5, 8, 51, 81, ... */
  char calibration_crc[8];       /* 4 hexadecimal digits in lower case, as read (Python
                                    keeps the text as the codec gives it); "" none */
  int32_t calibration_source;    /* depz_calibration_source */
} depz_camera_info_t;
```

### depz_camera_info

```c
DEPZ_API depz_status depz_camera_info(const depz_camera *c, depz_camera_info_t *out);
```

### depz_mode_t

```c
typedef struct {
  uint32_t struct_size;
  char slug[48];                 /* "640x360@30/MJPG/stereo": a stable key */
  int32_t width, height;         /* the raw frame (side by side for stereo) */
  int32_t eye_width, eye_height;
  double fps;                    /* the rate asked for, not the rate delivered */
  char fourcc[8];                /* "MJPG", "YUYV" */
  int32_t stereo;
  int32_t is_default;
  /* appended (N8a2): the mode's geometry on the sensor's picture */
  double scale_x, scale_y;       /* sensor pixels per frame pixel */
  double crop_x, crop_y;         /* the part shown, in sensor pixels (0, 0: from the corner) */
  char eye[8];                   /* a single-eye mode of a two-eye camera: the eye it shows, "left" or "right"
                                  * (depz_camera_mode_at: of this camera; its frames are that eye's); "" otherwise */
  char kind[24];                 /* "native", "scale"; a removed mode's "anisotropic", "crop", "crop_anisotropic" */
} depz_mode_t;
```

One capture mode the SDK offers. Python: CaptureMode (its geometry:
ModeGeometry; the eye's pixel (x, y) shows the sensor's point
(crop_x + (x + 0.5) \* scale_x - 0.5, crop_y + (y + 0.5) \* scale_y - 0.5)).

### depz_camera_mode_count

```c
DEPZ_API depz_status depz_camera_mode_count(const depz_camera *c, size_t *n);
```

See [`depz_mode_t`](#depz_mode_t).

### depz_camera_mode_at

```c
DEPZ_API depz_status depz_camera_mode_at(const depz_camera *c, size_t i, depz_mode_t *out);
```

See [`depz_mode_t`](#depz_mode_t).

### depz_camera_family_modes_count

```c
DEPZ_API depz_status depz_camera_family_modes_count(const char *camera_family, size_t *n);
```

The capture modes offered for every camera of a family, without a camera (Python:
spec_by_camera_family(f).modes); a camera with a newer firmware may have more
(depz_camera_mode_at: a frame size then has several rates). camera_family: "varius", "minima",
"clarity", "odin", "odin_mini"; another has none (n = 0), as the family
controls (depz_camera_family_controls_count).

### depz_camera_family_mode_at

```c
DEPZ_API depz_status depz_camera_family_mode_at(const char *camera_family, size_t i, depz_mode_t *out);
```

See [`depz_camera_family_modes_count`](#depz_camera_family_modes_count).

### depz_camera_family_mode

```c
DEPZ_API depz_status depz_camera_family_mode(const char *camera_family, const char *slug, depz_mode_t *out);
```

A camera family's mode by its slug (Python: CameraSpec.get_mode): DEPZ_OK for
an offered one; DEPZ_E_MODE_NOT_OFFERED for one the firmware advertises that
the SDK does not offer (a crop of the sensor's picture, or squeezed
unevenly: the reference's message and details, \*out filled with it all the
same); DEPZ_E_NOT_FOUND for a slug the family has no mode of, or a family
there is none of.

## Camera models: the product catalog

### depz_camera_model_t

```c
typedef struct {
  uint32_t struct_size;
  char id[16];                   /* the catalog's variant id: "v_BC6C" */
  char sku[128];                 /* the sku of today */
  int32_t former_sku_count;      /* the skus it had before (depz_camera_model_former_sku) */
  char serial_prefix[8];         /* a valid serial is this prefix + exactly 8 of A-Z 0-9 */
  char camera_family[16];        /* "varius", "minima", "clarity", "odin", "odin_mini" */
  char firmware_image[16];       /* the family's image (a Varius V: "varius") */
  char usb_pid[8];               /* the model's USB product id: 4 lower-case hex digits */
  int32_t eye_rotations_deg[2];  /* the left and the right eye's turn: 0, 90, -90 (a Varius V), of
                                    sensors that send the picture as they are mounted; a firmware can
                                    turn one of them: a camera's own are depz_camera_info_t's */
  int32_t eyes_swapped;          /* 1: the left eye in the frame's right half (Ultra Short Varius V) */
  int32_t mono;                  /* 1: one eye (an Odin), 0: stereo (Python: CameraModel.mono) */
  char lens_class[16];           /* "narrow" ... "panoptic" */
  double baseline_m;             /* the nominal baseline; NaN: mono, or none in the catalog */
  char name[128];                /* the catalog's full model name: "Stereo Camera Clarity ..." */
  char short_name[96];           /* the name without kind words and version (the viewer's) */
} depz_camera_model_t;
```

One camera model of the catalog (contracts/camera_models.json): what a valid
serial names. Data compiled into the library: no I/O, no context. Python:
CameraModel (former_skus: depz_camera_model_former_sku).

### depz_camera_model_of_serial

```c
DEPZ_API depz_status depz_camera_model_of_serial(const char *serial, depz_camera_model_t *out);
```

The model a valid serial names (the bare serial "VRX6L1PSJ4", not the serial
word). A serial that is not valid: DEPZ_E_NOT_FOUND. Python:
camera_model_of_serial (None).

### depz_camera_model_of_pid

```c
DEPZ_API depz_status depz_camera_model_of_pid(const char *pid, depz_camera_model_t *out);
```

The model of a USB product id: 4 hexadecimal digits, any case ("E004").
None: DEPZ_E_NOT_FOUND. Python: depz_camera_metadata_codec.codec.camera_model_of_pid.

### depz_camera_model_of_sku

```c
DEPZ_API depz_status depz_camera_model_of_sku(const char *sku, depz_camera_model_t *out);
```

The model of a catalog sku, of today or a former one. None: DEPZ_E_NOT_FOUND.
Python: depz_camera_metadata_codec.codec.camera_model_of_sku.

### depz_camera_model_former_sku

```c
DEPZ_API depz_status depz_camera_model_former_sku(const char *id, size_t i, char *buf, size_t cap,
                                                  size_t *needed);
```

Former sku i of the model with this id. Text: section 4 (buf, cap, needed).
An id the catalog has not: DEPZ_E_NOT_FOUND; i >= former_sku_count:
DEPZ_E_INVALID_ARGUMENT.

## Calibration

### depz_calibration

```c
typedef struct depz_calibration depz_calibration;
```

A calibration: a value, never changed once made. The camera's base
calibration, the one a pipeline has in force (with its correction) at the
time of the call, or one read from its JSON. A change (another size, a
control, a canvas) makes a new calibration. Python: Calibration.

### depz_camera_calibration

```c
DEPZ_API depz_status depz_camera_calibration(const depz_camera *c, depz_calibration **out);
```

### depz_camera_stored_correction

```c
DEPZ_API depz_status depz_camera_stored_correction(const depz_camera *c, int32_t *stored, double terms[4]);
```

A camera's stored correction, without a pipeline (Python: stored_correction(serial)):
the correction (four angles, radians: terms = pitch, roll, yaw, ty, the order of
depz_pipeline_apply_correction) that a pipeline started on the camera puts in force
before its first measurement; \*stored 1 with terms set, or 0 with terms all 0 when
there is none. Read as a pipeline reads it: the camera's storage controls through a
control handle of its own (no stream), the web copy only when they hold no valid
correction for this base calibration. None ("no correction"): controls never written
(the state after a flash), a stored zero correction (what depz_camera_clear_correction
and depz_recal_reset store), controls that hold no valid correction for this base
(unreadable, a check that fails, another calibration's, an unknown layout) and no web
copy of one either, a correction too large to be real (a pipeline does not restore it);
also a camera that has none: a mono camera, a lens model without recalibration, a
camera read through usbfs (depz_camera_from_usb_fd), no calibration,
depz_config_t.correction_store off. Only reads. DEPZ_E_CAMERA_NOT_FOUND when the
control handle finds the camera gone; any other failure of the read is no correction
(as for the pipeline). DEPZ_E_INVALID_ARGUMENT for a NULL argument.

### depz_camera_corrected_calibration

```c
DEPZ_API depz_status depz_camera_corrected_calibration(const depz_camera *c, depz_calibration **out);
```

The camera's calibration with its stored correction in force, without a pipeline
(Python: camera_calibration(serial, corrected=True), the default): the calibration a
pipeline started on the camera rectifies with before its first measurement - the base
calibration with depz_camera_stored_correction's correction applied as the pipeline
applies it. No stored correction is no error: the base calibration (as
depz_camera_calibration). Only reads. Errors: depz_camera_stored_correction's,
depz_camera_calibration's.

### depz_camera_clear_correction

```c
DEPZ_API depz_status depz_camera_clear_correction(depz_camera *c);
```

Erases the camera's stored correction, without a pipeline (Python:
clear_correction(serial)): stores "no correction" exactly as depz_recal_reset stores
it - the zero correction written into the camera's storage controls during a short
stream of its own (the camera saves them when a stream closes) and its web copy
(waited for a few seconds; a web failure does not fail the call, the next pipeline
start makes it up). Afterwards depz_camera_stored_correction gives none and
depz_camera_corrected_calibration the base calibration. A camera that holds none is
cleared all the same. Errors: what opening the camera's source gives
(DEPZ_E_CAMERA_NOT_FOUND, DEPZ_E_CAMERA_BUSY while another program streams it, ...);
DEPZ_E_CAMERA_BUSY when another program holds its write lock; DEPZ_E_UNAVAILABLE where
nothing can be stored (details {"reason": "mono" | "lens_model" | "no_store" (a camera
read through usbfs, depz_config_t.correction_store off) | "no_place", "serial"});
DEPZ_E_IO_ERROR when the camera did not take the write (reason "camera_refused",
"camera_write_failed"); DEPZ_E_INVALID_ARGUMENT for a NULL c.

### depz_calibration_info_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t is_stereo;
  double baseline_m;             /* 0 for a mono calibration */
  int32_t image_width, image_height;  /* the eye size the calibration is for */
  char lens_model[32];           /* Calibration.lens_model: "opencv5", "opencv8", "kb4", "eucm",
                                  * "splined" (contracts/calibration/lens_models.json) */
  /* Appended (struct_size): */
  double focal_native_px;        /* the rectified focal length at the image size, px (a
                                    wide-angle model: the lens's own pixels per radian on
                                    the left eye's axis) */
  double focal_canvas_px;        /* the canvas's (depz_calibration_with_canvas); NaN without one */
  /* Appended (struct_size): focal_native_px * baseline_m / image_width, metres: the number
   * that turns a stereo model's disparity limits into distances at any frame size
   * (depth = range_factor_m * frame width / disparity). NaN for a mono calibration or one
   * without a usable geometry (not above 0). The factor of a pipeline rectifying with
   * another rectify_alpha: this field of depz_calibration_with_control_number(cal,
   * "rectify_alpha", alpha). Python: Calibration.range_factor_m() (None for NaN). */
  double range_factor_m;
} depz_calibration_info_t;
```

### depz_calibration_info

```c
DEPZ_API depz_status depz_calibration_info(const depz_calibration *cal, depz_calibration_info_t *out);
```

### depz_calibration_to_json

```c
DEPZ_API depz_status depz_calibration_to_json(const depz_calibration *cal, char *buf, size_t cap,
                                              size_t *needed);
```

The SDK calibration JSON (contracts/calibration/sdk_json.md). Buffer rule
as depz_last_error_details.

### depz_calibration_release

```c
DEPZ_API void depz_calibration_release(depz_calibration *cal);
```

See [`depz_calibration_to_json`](#depz_calibration_to_json).

### depz_calibration_from_json

```c
DEPZ_API depz_status depz_calibration_from_json(const char *json, depz_calibration **out);
```

A calibration read from the SDK calibration JSON: one camera (mono) or two
(stereo: left, then right), the lens model named by polymorphic_name. Text
that is not such a calibration: DEPZ_E_CALIBRATION_MALFORMED. Python:
Calibration.from_json.

### depz_calibration_rescaled

```c
DEPZ_API depz_status depz_calibration_rescaled(const depz_calibration *cal, int32_t width, int32_t height,
                                               depz_calibration **out);
```

A new calibration for eyes of width x height, the same aspect ratio as the
image size: fx, fy times s = width / image width, cx' = (cx + 0.5) \* s - 0.5
(cy alike); distortion, rotation and translation unchanged; no canvas. A
size not > 0 or another aspect ratio: DEPZ_E_INVALID_ARGUMENT. Python:
Calibration.rescaled.

## Frames: pulled, reference counted

### depz_frame

```c
typedef struct depz_frame depz_frame;
```

### depz_pixel_format

```c
typedef int32_t depz_pixel_format;
enum {
  DEPZ_PIX_BGR8 = 1,             /* 3 x uint8 */
  DEPZ_PIX_F32 = 2,              /* 1 x float32 */
  DEPZ_PIX_XYZ_F32 = 3           /* 3 x float32 */
};
```

### depz_image_kind

```c
typedef int32_t depz_image_kind;
enum {
  DEPZ_IMAGE_RAW = 1,            /* a grabbed frame decoded (side by side for stereo): see depz_frame_image */
  DEPZ_IMAGE_LEFT = 2,           /* raw left eye, BGR8 (a one-eye mode has the eye it shows only: depz_mode_t.eye) */
  DEPZ_IMAGE_RIGHT = 3,          /* raw right eye, BGR8 */
  DEPZ_IMAGE_RECTIFIED_LEFT = 4, /* rectified on the model's canvas, BGR8 */
  DEPZ_IMAGE_RECTIFIED_RIGHT = 5,
  DEPZ_IMAGE_DISPARITY = 6,      /* canvas pixels, F32; valid above 0.1 px */
  DEPZ_IMAGE_DEPTH = 7,          /* metres, F32; 0 = no depth */
  DEPZ_IMAGE_POINT_CLOUD = 8,    /* metres, XYZ_F32, rectified frame of frame_info.eye */
  /* Inside a stage's process only (Python: StageFrame.left / right): the whole
   * canvas the stage reads, BGR8, the pipeline's own buffer (no copy; the same
   * buffer frame after frame until the canvas is built again), its pixels valid
   * until process returns: the pipeline rectifies the next frames into it. Its
   * memory stays allocated while a reference of the frame is held
   * (depz_frame_retain), so a pointer kept past process never dangles. Absent
   * elsewhere (unavailable); depz_frame_put_image of these kinds is refused
   * (DEPZ_E_INVALID_ARGUMENT). */
  DEPZ_IMAGE_CANVAS_LEFT = 9,
  DEPZ_IMAGE_CANVAS_RIGHT = 10
};
```

The images of a frame.

### depz_image_t

```c
typedef struct {
  uint32_t struct_size;
  const void *data;
  int32_t width, height;
  int32_t stride_bytes;
  depz_pixel_format format;
} depz_image_t;
```

An image of a frame. data belongs to the frame and is valid until the
frame's last reference is released. The library never writes it again.

### depz_eye

```c
typedef int32_t depz_eye;
enum { DEPZ_EYE_DEFAULT = 0, DEPZ_EYE_LEFT = 1, DEPZ_EYE_RIGHT = 2 };
```

### depz_frame_info_t

```c
typedef struct {
  uint32_t struct_size;
  int64_t frame_number;          /* the pipeline's counter (0 for a grabbed frame) */
  int64_t pts_us;                /* source-local time of the capture library */
  int64_t source_frame_index;    /* index in a recording; -1 live */
  int64_t sequence;              /* a grabbed frame: the source's frame counter, from 1, never reset
                                  * (a camera: the frames captured, a gap is frames this program did
                                  * not take or that came damaged; a recording, an own source: the
                                  * grabs); -1 in a pipeline frame */
  depz_eye eye;                  /* the eye depth and point cloud are in */
  int32_t right_shift_px;        /* the pipeline's disparity offset */
  int32_t is_snapshot;
  int32_t has_roi;
  double roi_x, roi_y, roi_w, roi_h;  /* fractions of the rectified frame, when has_roi */
  /* The pinhole intrinsics of this frame's images (the rectified eyes, disparity,
   * depth and point cloud; the canvas it was rectified onto: it can change while the
   * pipeline runs), in their pixels: the padding and the region of the canvas taken
   * into account; NaN for a view window (a wide-angle lens: depz_frame_view maps its
   * pixels).
   * has_intrinsics 0 for a source without a calibration. Python: FramePacket.intrinsics
   * (Intrinsics: fx, fy, cx, cy). */
  int32_t has_intrinsics;
  double intrinsics_fx, intrinsics_fy, intrinsics_cx, intrinsics_cy;
  /* Appended (struct_size): the camera's own record of a frame this frame's exposure was
   * taken from: a DEPZ Odin's (firmware feature frame-info, contracts/frame-info) or the block
   * a stereo camera writes into its MJPG pictures (a Varius from firmware 6 on, a Varius V from 7,
   * a Minima from 5, a Clarity from 4; contracts/frame-block; both eyes exposed alike), live or recorded; has_frame_record 0: the
   * exposure came from the controls (the frame_record_* fields are 0). The frame it
   * was recorded for (the stream's numbering), the camera's frame counter, the
   * exposure and the frame length in sensor lines. Python: RawFrame.frame_record
   * (CameraFrameRecord: frame, counter, exposure_lines, frame_length_lines). */
  int32_t has_frame_record;
  int64_t frame_record_frame;
  int64_t frame_record_counter;
  int64_t frame_record_exposure_lines;
  int64_t frame_record_frame_length_lines;
  /* Appended (struct_size): the raw camera-clock record the frame's timing was made
   * from: the frame's UVC payload headers summed up (Linux, a live camera with its
   * metadata node, or a recording of one); has_device_time 0: the system gave none
   * (the device_time_* fields are then 0). The driver's buffer sequence and timestamp
   * (host clock, ns), the payload headers counted, complete 0 when the metadata buffer
   * overflowed; then camera clock ticks (u32), -1 when absent: the PTS the frame's data
   * carries, the STC of the first header carrying it after another PTS, of the EOF
   * header and of the least late header (the clock sync's sample), and that header's
   * host time (ns). Python: RawFrame.device_time (UvcFrameTime: sequence, buffer_ns,
   * headers, complete, pts, first_data_stc, eof_stc, sync_stc, sync_host_ns; None for
   * -1). */
  int32_t has_device_time;
  int32_t device_time_complete;
  int64_t device_time_sequence;
  int64_t device_time_buffer_ns;
  int64_t device_time_headers;
  int64_t device_time_pts;
  int64_t device_time_first_data_stc;
  int64_t device_time_eof_stc;
  int64_t device_time_sync_stc;
  int64_t device_time_sync_host_ns;
} depz_frame_info_t;
```

### depz_frame_info

```c
DEPZ_API depz_status depz_frame_info(const depz_frame *f, depz_frame_info_t *out);
```

### depz_frame_calibration

```c
DEPZ_API depz_status depz_frame_calibration(const depz_frame *f, depz_calibration **out);
```

The calibration the frame was rectified with, its canvas on it (a new
reference: depz_calibration_release): not changed by what the pipeline does
after (a correction, a control, a recording's next calibration), so its
baseline and depz_calibration_eye_rectification describe this frame's
images where depz_pipeline_calibration may already be the next one. A frame
not rectified (a source without a calibration, a grabbed frame):
DEPZ_E_UNAVAILABLE. Python: FramePacket.calibration.

### depz_clock_domain

```c
typedef int32_t depz_clock_domain;
enum { DEPZ_CLOCK_LINUX_MONOTONIC = 1, DEPZ_CLOCK_WINDOWS_QPC = 2, DEPZ_CLOCK_MACOS_MACH = 3 };
```

### depz_time_source

```c
typedef int32_t depz_time_source;
enum { DEPZ_TIME_DEVICE_CLOCK = 1, DEPZ_TIME_ARRIVAL = 2 };
```

### depz_frame_timing_t

```c
typedef struct {
  uint32_t struct_size;
  int64_t exposure_start_ns;     /* start of the first row's exposure */
  int64_t exposure_end_ns;       /* end of the last row's exposure (its readout) */
  int64_t mid_exposure_ns;       /* (start + end) / 2 */
  int64_t exposure_ns;
  int64_t row_time_ns;
  int64_t timestamp_uncertainty_ns;
  int64_t exposure_uncertainty_ns;
  depz_clock_domain clock_domain;
  depz_time_source time_source;
  int32_t has_utc_offset;
  int64_t utc_offset_ns;         /* UTC (Unix epoch ns) = host time + this, when has_utc_offset */
  int32_t rows;                  /* rows per eye of the captured frame; 0 when not known */
  /* The camera's `gain` control the frame was taken with (its value, not a factor), when it is
   * certain: written by this program in manual exposure or by the SDK's automatic exposure, and in
   * force for this frame; or said by the camera in the picture (MJPG; a Varius from firmware
   * 6 on, a Varius V from 7, a Minima from 5, a Clarity from 4; contracts/frame-block), then in the camera's own automatic too. has_gain 0:
   * not known (the camera's own automatic runs, the value was only read back, or the frame lies
   * around a change of it). */
  int32_t has_gain;
  double gain;
} depz_frame_timing_t;
```

When the frame's rows were exposed, on the host clock (ns). Python:
FrameTiming; the model and its vectors: contracts/camera-timing/. Row y of
the captured frame was exposed from exposure_start_ns + y \* row_time_ns for
exposure_ns. A frame without timing (a schema 4 recording): unavailable.

### depz_frame_timing

```c
DEPZ_API depz_status depz_frame_timing(const depz_frame *f, depz_frame_timing_t *out);
```

See [`depz_frame_timing_t`](#depz_frame_timing_t).

### depz_picture

```c
typedef int32_t depz_picture;
enum {
  DEPZ_PICTURE_RAW = 1,          /* an eye as delivered: DEPZ_IMAGE_LEFT, DEPZ_IMAGE_RIGHT */
  DEPZ_PICTURE_RECTIFIED = 2,    /* DEPZ_IMAGE_RECTIFIED_LEFT, DEPZ_IMAGE_RECTIFIED_RIGHT */
  DEPZ_PICTURE_DEPTH = 3         /* the grid of disparity, depth and point cloud */
};
```

A picture of a pipeline's frame, for the time of its points. 0 is none of them: the caller
always says which one, for the same pixel has another time in each.

### depz_frame_point_time

```c
DEPZ_API depz_status depz_frame_point_time(const depz_frame *f, depz_picture picture, depz_eye eye, const double *x,
                                           const double *y, size_t n, int64_t *start_ns, int64_t *middle_ns,
                                           int64_t *end_ns);
```

When points of a picture were exposed, on the host clock (ns; depz_frame_timing_t's
clock_domain): a rolling shutter gives every row of the sensor its own time, and after the
turn of the eyes and the rectification a pixel's row in the picture is not its row in the
sensor. Everything between is taken from the frame, which keeps the rectification it was made
with. The rule and its vectors: contracts/point-time/. x, y: n points in pixels of that picture
(pixel centres at whole numbers, fractions allowed); start_ns, middle_ns, end_ns: n values each,
any of them may be NULL. eye: DEPZ_EYE_DEFAULT is the left one, the right one of a frame that has only it. The images need not be in the frame.
DEPZ_PICTURE_DEPTH in the eye the maps are in (depz_frame_info_t.eye): as rectified. In the other eye:
when that eye saw the same point (at x - disparity; needs DEPZ_IMAGE_DISPARITY in the frame and
maps in the left eye, else DEPZ_E_INVALID_STATE).
A point without a time gets INT64_MIN in all three, the others keep theirs: outside the picture
(or NaN), outside the lens circle, a rectified pixel that shows nothing of the eye, no disparity there.
middle_ns may be off by timestamp_uncertainty_ns + exposure_uncertainty_ns / 2 of the frame's
timing, mostly in common for all its points.
DEPZ_E_INVALID_ARGUMENT: picture or eye is none of theirs (picture 0 too), the other eye of a one-eye
frame. DEPZ_E_UNAVAILABLE: a frame without timing (a program's own source gives none), one that no
pipeline made (a grabbed one), the rectified or depth picture of a frame that was not rectified.
Python: FramePacket.point_time_ns.

### depz_frame_point_time_offsets

```c
DEPZ_API depz_status depz_frame_point_time_offsets(const depz_frame *f, depz_picture picture, depz_eye eye,
                                                   depz_image_t *out);
```

How long after exposure_start_ns the exposure of each pixel of a picture starts: F32, ns, of the
picture's size; NaN where there is no time. Offsets, not times: add them to exposure_start_ns in
float64 or int64 (float32 cannot hold a host time). They do not depend on the exposure and stay the
same memory while the rectification and the camera mode do; only the other eye of
DEPZ_PICTURE_DEPTH is made for each frame. out->data is valid until the frame's last reference is
released. Errors as depz_frame_point_time. Python: FramePacket.point_time_offsets_ns.

### depz_frame_image

```c
DEPZ_API depz_status depz_frame_image(const depz_frame *f, depz_image_kind kind, depz_image_t *out);
```

The image of this kind; a stream the frame does not carry: unavailable.
A frame grabbed from a camera or a recording is decoded by the first call that
asks for its DEPZ_IMAGE_RAW, LEFT or RIGHT, once, on that thread (a call from
another thread meanwhile waits); any thread, also after the source was closed or
released. Bytes that do not decode (a damaged frame): DEPZ_E_UNAVAILABLE at every
call; skip the frame. Python: FrameSource.decode_to_bgr(raw), None then.

### depz_frame_payload

```c
DEPZ_API depz_status depz_frame_payload(const depz_frame *f, const void **data, size_t *size);
```

A grabbed frame's bytes as the camera sent them (MJPEG or YUYV, by the
mode's fourcc); valid until the frame is released. Nothing is decoded.

### depz_frame_retain

```c
DEPZ_API depz_frame *depz_frame_retain(depz_frame *f);  /* one more reference; returns f */
```

one more reference; returns f

### depz_frame_release

```c
DEPZ_API void depz_frame_release(depz_frame *f);  /* one reference less */
```

one reference less

## Sources

### depz_source

```c
typedef struct depz_source depz_source;
```

### depz_source_create_camera

```c
DEPZ_API depz_status depz_source_create_camera(depz_camera *c, const char *mode_slug,
                                               int32_t out_eye_w, int32_t out_eye_h,
                                               depz_source **out);
```

A live camera. mode_slug: a depz_mode_t slug; NULL: the camera's default.
out_eye_w / out_eye_h: the eye size delivered; 0, 0: the camera's rule.
Opens nothing.

### depz_source_set_base_calibration

```c
DEPZ_API depz_status depz_source_set_base_calibration(depz_source *s, const depz_calibration *cal,
                                                      int32_t has_correction_store);
```

A live camera's base calibration given by the program in place of the one the
camera was resolved with (Python: CameraSource over a CameraInfo whose
base_calibration is not the camera's, e.g. one built by hand). It is the source's
base calibration (depz_source_base_calibration) and, for every pipeline built on the
source afterwards, the calibration before any recalibration: the canvas, the depth
and recalibration's base. Kept across a close and reopen of the source.
cal is borrowed for the call: the caller keeps its reference and may release it at
once; the library keeps what it needs. A calibration of another eye size than the
capture's is scaled to it, as every calibration is, never refused. cal NULL: the
camera's own again, with its correction store (has_correction_store is then ignored).
has_correction_store (0 or 1): 1 keeps the camera's correction store (recalibration
reads and writes the camera's stored correction), as the reference does while
CameraInfo.\_base_record is set; 0: none, as the reference's for a CameraInfo built
by hand (\_base_record None). Give 1 only when cal is the camera's own calibration (an
equal copy): with another, the corrections stored to the camera would be relative to
the wrong base.
As the reference's CameraSource.is_mono: a mono calibration makes the source of a
stereo camera mono (depz_source_info_t.is_stereo 0: the picture as it comes is the one
eye; its size stays the mode's); a stereo calibration on a mono camera leaves it mono
(its left eye is the one used). A source that is not a live camera, or has_correction_store not 0 or 1:
DEPZ_E_INVALID_ARGUMENT; an open source, or one a pipeline runs on:
DEPZ_E_INVALID_STATE.

### depz_replay_mode

```c
typedef int32_t depz_replay_mode;
enum {
  DEPZ_REPLAY_REALTIME = 0,      /* as the camera delivered: late frames are dropped */
  DEPZ_REPLAY_EVERY_FRAME = 1    /* every frame, none dropped */
};
```

### depz_replay_options_t

```c
typedef struct {
  uint32_t struct_size;
  depz_replay_mode replay_mode;  /* default DEPZ_REPLAY_REALTIME */
  depz_switch loop;              /* default off */
  depz_switch pace_playback;     /* never faster than recorded; default on */
} depz_replay_options_t;
```

### depz_replay_options_init

```c
static inline void depz_replay_options_init(depz_replay_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
  o->replay_mode = DEPZ_REPLAY_REALTIME;
  o->loop = DEPZ_SWITCH_DEFAULT;           /* off */
  o->pace_playback = DEPZ_SWITCH_DEFAULT;  /* on */
}
```

### depz_source_create_recording

```c
DEPZ_API depz_status depz_source_create_recording(depz_context *ctx, const char *path,
                                                  const depz_replay_options_t *opt,
                                                  depz_source **out);
```

A recording (contracts/recording/FORMAT.md, schema 6). opt NULL: the
defaults. Schema 3: DEPZ_E_RECORDING_NEEDS_MIGRATION (migration is in the
tools package); any other schema, or none: DEPZ_E_RECORDING_UNSUPPORTED.

### depz_source_open

```c
DEPZ_API depz_status depz_source_open(depz_source *s);
```

### depz_source_grab

```c
DEPZ_API depz_status depz_source_grab(depz_source *s, int32_t timeout_ms, depz_frame **out);
```

One raw frame, waiting up to timeout_ms (-1: no limit): the camera's bytes,
the frame's number and times; its picture is decoded when first asked for
(depz_frame_image, which also says that a damaged frame has none). Nothing within
the time: DEPZ_E_TIMEOUT. The end of a finite source (a recording that
does not loop): DEPZ_E_END_OF_STREAM (Python: None with at_eof set). Not
open: DEPZ_E_INVALID_STATE; a camera closed after it was opened:
DEPZ_E_TIMEOUT at once (Python: None, the gap of a reopen). While a pipeline runs on the source:
DEPZ_E_BUSY. A source that can give no more frames (a camera gone): its
failure's code. One consumer only.

### depz_source_close

```c
DEPZ_API depz_status depz_source_close(depz_source *s);
```

Closes it; closed already: DEPZ_OK. A program's own source may call it from
its own callbacks (open, grab, close): it does not wait for the call it is in.
Inside a fan-out callback of the source (depz_source_add_fanout):
DEPZ_E_INVALID_STATE.

### depz_source_release

```c
DEPZ_API void depz_source_release(depz_source *s);
```

See [`depz_source_close`](#depz_source_close).

### depz_source_info_t

```c
typedef struct {
  uint32_t struct_size;
  char serial[64];
  char name[384];
  char camera_family[16];        /* "" when unknown */
  int32_t width, height;         /* the frame as delivered */
  double fps;                    /* the rate asked for */
  int32_t is_live;
  int32_t is_stereo;
  /* Appended (struct_size): the clock the source's times are on, known at open
     (Python: SourceInfo.clock_domain): the host clock's name ("linux_monotonic",
     "windows_qpc", "macos_mach"), a recording's CLOCK_DOMAIN tag as written;
     "unknown" when not known (a program's own source that says none). */
  char clock_domain[32];
  /* Appended (struct_size): the payload's format, known at open (Python:
     FrameSource.fourcc): "MJPG" / "YUYV" (a program's own source may give any
     case; the library upper-cases it, as the reference's source.fourcc.upper());
     "" = no payload. NUL-terminated, at most 7 characters: an unterminated
     array or characters other than letters and digits fail the open with
     DEPZ_E_INVALID_DATA {"fourcc"}; a well-formed format a recording does not
     keep (H264) is refused only by depz_recording_start. Constant from open to
     close; a source that changes its mode closes and opens again (a recording
     ends at close). A camera and a recording report theirs. */
  char fourcc[8];
  /* Appended (struct_size): 1 while this stream's exposures come from the
     camera's own record of each frame (a DEPZ Odin with the firmware feature
     frame-info, on Linux) - read when asked: 0 once the thread that reads them
     gave up; for a Varius that writes them into its MJPG pictures
     (contracts/frame-block) 1 when the last picture had one; 0 for every
     other source (a recording, a program's own).
     Python: CameraSource.frame_records_active. */
  int32_t is_frame_records_active;
} depz_source_info_t;
```

Python: SourceInfo, without os_id (never shown outside).

### depz_source_info

```c
DEPZ_API depz_status depz_source_info(const depz_source *s, depz_source_info_t *out);
```

Before open: DEPZ_E_INVALID_STATE.

### depz_source_anchors_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t has_t0_monotonic;   /* 0: none (the field is 0) */
  int64_t t0_monotonic_ns;    /* on depz_source_info_t.clock_domain's clock */
  int32_t has_t0_utc;         /* 0: none (the field is 0) */
  int64_t t0_utc_ns;          /* UTC (Unix epoch) of pts_us = 0 */
} depz_source_anchors_t;
```

The anchors of pts_us = 0 (Python: FrameSource.t0_monotonic_ns, t0_utc_ns).
Filled by a program's own source (its vtable's t0 callback): the library
sets struct_size and has\_\* = 0 before the call; the source sets has\_\* = 1
for what it knows and writes only fields within out->struct_size. The
values are constant while the source is open (its pts_us = 0 does not move;
the reference keeps t0_monotonic_ns across a reopen).

**The source's pump: counters, anchors, fan-out (Python: FrameSource.stats, get_pump_stats, t0_monotonic_ns / t0_utc_ns, add_fanout / remove_fanout)**

For all of them: s NULL (and out NULL where there is one, fn NULL for the
fan-out) is DEPZ_E_INVALID_ARGUMENT.

### depz_source_stats_t

```c
typedef struct {
  uint32_t struct_size;
  int64_t frames_captured;       /* a camera: frames read from the device since the source
                                    was made (across a reopen) */
  int64_t frames_lost;           /* a camera: frames lost in the current stream: gaps in the
                                    driver's frame sequence (Linux only), and JPEGs that came
                                    with a part of the picture missing (dropped) */
  int64_t packets_without_time;  /* a camera: packets without a timestamp (skipped) */
  int64_t frames_skipped_at_start; /* a camera: pictures of the current stream that carried the
                                    camera's calibration as a strip over the first lines (a Varius from firmware 8
                                    on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on; else 0). Nobody gets them;
                                    they count in frames_captured, not in frames_lost, and take
                                    no sequence */
} depz_source_stats_t;
```

Python: SourceStats, what FrameSource.stats() gives.

### depz_source_stats

```c
DEPZ_API depz_status depz_source_stats(const depz_source *s, depz_source_stats_t *out);
```

The source's counters now. All zero for a recording and a program's own
source (the reference counts nothing there), and for a camera never opened.

### depz_source_pump_stats

```c
DEPZ_API depz_status depz_source_pump_stats(depz_source *s, int64_t *grabbed, int64_t *dropped);
```

Frames the source's own capture thread (its pump) read and dropped
(drop-to-latest) since the last call; both reset on read, also when both
pointers are NULL. A source with a pump (a camera, a realtime recording)
counts whether open or not (none read: 0 and 0); one without (an every-frame
recording, a program's own source) gives 1 and 0 per call, so that a
consumer's per-frame metrics still tick. A pipeline running on the source is
its reader (it reads it every frame for its metrics, as the reference's): a
program's call then takes counts from the pipeline's metrics.

### depz_source_anchors

```c
DEPZ_API depz_status depz_source_anchors(const depz_source *s, depz_source_anchors_t *out);
```

The anchors of pts_us = 0 now (depz_source_anchors_t, above). A camera:
none of either until its first frame (the UTC one is taken again at the
first frame after each open). A recording: has\_\* 1 always, with 0
before open and when the tag is missing (a malformed file: FORMAT.md
requires T0_HOST_NS), as the reference's MkvSource gives ints. A program's
own source: what its vtable's t0 callback gave once a recording asked it
(each has\_\* as it said), none before and without the callback.

### depz_source_fanout_fn

```c
typedef depz_status (*depz_source_fanout_fn)(void *user, depz_frame *frame);
```

A frame as the source's capture thread read it, before drop-to-latest,
borrowed for the call (depz_frame_retain to keep it): depz_frame_payload,
depz_frame_info and depz_frame_timing work on it; it has no pictures
(depz_frame_image: DEPZ_E_UNAVAILABLE). Return DEPZ_OK; another status is
logged, nothing else follows (the frame goes on).

### depz_source_add_fanout

```c
DEPZ_API depz_status depz_source_add_fanout(depz_source *s, depz_source_fanout_fn fn, void *user,
                                            int32_t *fans_out);
```

Calls fn(user, frame) for every frame the source reads, on its capture
thread, at the full rate (Python: FrameSource.add_fanout; the recorder's
feed). It must be cheap (hand the frame to a queue). The registrations are
called one after another in the order they were added, never at the same
time as each other. \*fans_out (may be NULL): 1 when the source will really
call it (it has a pump: a camera, a realtime recording; open or not), 0 when
not (an every-frame recording, a program's own source): registered either
way. Kept across a reopen. The same (fn, user) twice: called twice. From
inside a callback: allowed, it takes effect from the next frame. fn may
release the source, also its last reference: the release returns at once,
and the source ends on another thread when the callback has returned. None
is called once the source's release began. What waits for fn to return is
refused inside it, DEPZ_E_INVALID_STATE: closing the source, stopping a
pipeline on it. A release of that pipeline returns at once, and the pipeline
ends on another thread; fn may be called until then. fn must not make any
other call on the source or on that pipeline that waits (a replay's pause or
seek, the source's counters).

### depz_source_remove_fanout

```c
DEPZ_API depz_status depz_source_remove_fanout(depz_source *s, depz_source_fanout_fn fn, void *user);
```

Removes one registration of (fn, user); none: nothing. When it returns, fn
is not running for it on the capture thread and will not be called again;
from inside a callback (on the capture thread): allowed, it returns without
waiting for the call it is in.

**The source's decode of its own bytes (open: Python FrameSource.decode_to_bgr, decode_to_gray; CameraSource's and MkvSource's)**

data/size: a frame's bytes as this source gave them (depz_frame_payload of a
grabbed or fanned-out frame), decoded with the source's own geometry: its
fourcc, its capture size, its eye rotation; a camera's BGR scaled to its
output eye size (INTER_AREA) first, then turned.
Layout: the whole frame, a stereo one both eyes side by side, each eye turned
in place (a Varius V: 90 degrees, so each eye's width and height swap; the
eyes stay side by side).
Before open: a recording (its size comes from the file at open):
DEPZ_E_INVALID_STATE for a raw fourcc (the reference's FrameSource raises
invalid_state, sources/base.py decode_to_bgr); MJPEG needs no size and
decodes. A camera never opened, or closed: no capture size and no output
size (the reference's \_release_device clears them, camera_source.py:771):
raw bytes give DEPZ_E_UNAVAILABLE (the reference's None: decode_raw at 0 x 0,
camera_source.py:889), MJPEG decodes at its own size, not scaled, turned once
the camera was opened (its eye rotation is taken at the first open).
Bytes that do not decode (a short raw payload, a damaged JPEG):
DEPZ_E_UNAVAILABLE, the reference's None (a dropped frame). A program's own
source has no bytes: DEPZ_E_UNAVAILABLE. s NULL, out NULL, data NULL with
size > 0: DEPZ_E_INVALID_ARGUMENT.
Threads: any thread, at the same time as the source's grab and fan-out (a
recorder decoding fanned-out frames); the geometry is read as one snapshot.
A source's mode and file are fixed, so bytes from an earlier open decode as
they did then. Not at the same time as depz_source_open / \_close of the
same source.

### depz_source_decode_bgr

```c
DEPZ_API depz_status depz_source_decode_bgr(const depz_source *s, const void *data, size_t size,
                                            depz_frame **out);
```

out: a new frame (depz_frame_release) holding only DEPZ_IMAGE_RAW, BGR8:
width = the output eye width x 2 for a stereo camera with an output eye
size, else the capture width (each eye's height for width after a turn).
Not a pipeline frame: depz_frame_info gives zeros (pts_us 0, sequence 0,
source_frame_index 0), depz_frame_timing and depz_frame_payload
DEPZ_E_UNAVAILABLE.

### depz_source_decode_gray

```c
DEPZ_API depz_status depz_source_decode_gray(const depz_source *s, const void *data, size_t size,
                                             int32_t reduce, uint8_t *buf, size_t cap,
                                             int32_t *width, int32_t *height);
```

Grayscale of the whole frame at the CAPTURE size divided by reduce (1, 2, 4
or 8; another: DEPZ_E_INVALID_ARGUMENT), never the output eye size, then
turned as above. The rounding differs by fourcc, as the reference's: a JPEG
is reduced while decoded and rounds up (IMREAD_REDUCED_GRAYSCALE_n: ceil(w /
reduce)); raw bytes give their luma box-averaged (INTER_AREA) to floor(w /
reduce) x floor(h / reduce). Rows packed (\*width bytes each) into buf.
The size query: buf NULL and cap 0 gives DEPZ_E_INVALID_ARGUMENT with \*width
and \*height set (the bytes decoded); call again with cap >= width \* height.
\*width and \*height are set whenever the bytes decode; cap below width \*
height: DEPZ_E_INVALID_ARGUMENT, nothing written to buf.

## Pipeline

### DEPZ_STREAM_*

```c
enum {
  DEPZ_STREAM_RAW = 1,
  DEPZ_STREAM_RECTIFIED = 2,
  DEPZ_STREAM_DISPARITY = 4,
  DEPZ_STREAM_DEPTH = 8,
  DEPZ_STREAM_CLOUD = 16
};
```

Streams of a pipeline (bits). Enabling one enables what it needs.

### depz_drop_policy

```c
typedef int32_t depz_drop_policy;
enum {
  DEPZ_DROP_OLDEST = 0,          /* a full output queue drops its oldest frame */
  DEPZ_DROP_BLOCK = 1,           /* the pipeline waits for the consumer */
  DEPZ_DROP_SOURCE_DEFAULT = 2   /* the source's: BLOCK for an every-frame replay (a slow
                                    consumer loses no frame), OLDEST otherwise */
};
```

### depz_roi_t

```c
typedef struct {
  uint32_t struct_size;
  double x, y, w, h;             /* fractions of the rectified frame */
  int32_t frame_width;           /* width of the whole frame at the model's scale, px */
} depz_roi_t;
```

Region of the rectified frame the model runs on (the depth stage; set while
it runs: depth.h). Python: InferenceRoi.

Recalibration settings. Defaults: DEPZ_RECAL_AUTO (continuous for a live
camera), persist on (the correction is written to the camera, with a copy
on the web), no term held.

### DEPZ_PROFILE_*

```c
enum { DEPZ_PROFILE_DEFAULT = 0, DEPZ_PROFILE_NORMAL = 1, DEPZ_PROFILE_LIGHT = 2 };
```

DEPZ_PROFILE_DEFAULT: this computer's (depz_board_info: light on a Raspberry Pi 4, else normal).

### depz_recal_config_t

```c
typedef struct {
  uint32_t struct_size;
  depz_recal_mode mode;
  depz_recal_profile profile;
  depz_switch persist;           /* default on */
  depz_switch web_copy;          /* with persist: a copy of the correction on the web; default on */
  uint32_t held_terms;           /* DEPZ_TERM_* bits auto-recalibration may not change */
} depz_recal_config_t;
```

See [`DEPZ_PROFILE_*`](#depz_profile_).

### depz_recal_config_init

```c
static inline void depz_recal_config_init(depz_recal_config_t *c) {
  memset(c, 0, sizeof *c);
  c->struct_size = (uint32_t)sizeof *c;
  c->mode = DEPZ_RECAL_AUTO;
  c->profile = DEPZ_PROFILE_DEFAULT;
  c->persist = DEPZ_SWITCH_DEFAULT;        /* on */
  c->web_copy = DEPZ_SWITCH_DEFAULT;       /* on */
  c->held_terms = 0;
}
```

See [`DEPZ_PROFILE_*`](#depz_profile_).

### depz_pipeline_config_t

```c
typedef struct {
  uint32_t struct_size;
  uint32_t streams;              /* DEPZ_STREAM_* bits; 0 (default): DEPZ_STREAM_DEPTH for a
                                    pipeline with stages, DEPZ_STREAM_RECTIFIED without */
  int32_t max_output_queue;      /* default 4 */
  int32_t pipeline_depth;        /* frames in flight; 0 (default): the SDK's rule, which
                                    also takes a live picture just before the engine is
                                    free. A number fills all places at once: older
                                    pictures, no more of them a second */
  depz_drop_policy output_drop_policy;  /* default DEPZ_DROP_SOURCE_DEFAULT */
  depz_switch photo_mode;        /* default off */
  const depz_recal_config_t *recalibration;  /* NULL: the defaults */
  const depz_roi_t *roi;         /* NULL: the whole frame; else Python InferenceRoi's rule:
                                    x, y, w, h finite, w and h > 0, inside the frame
                                    (x + w, y + h <= 1 + 1e-6), frame_width >= 32 */
  int32_t disparity_offset_px;   /* default 0 */
  depz_eye mono_eye;             /* the eye a mono model sees; default: left (a
                                    recording: the eye it recorded) */
  double no_frames_after_s;      /* a live source with no frame this long: no_frames in
                                    last_error and the source reopened once; still none
                                    this long after: given up on (a get with no limit
                                    gives DEPZ_E_NO_FRAMES); default 10; < 0: never
                                    (Python None); 0 or NaN: refused */
  /* Appended (struct_size): the canvas when no stage asks for one (a pipeline without
     stages: rectified frames); 0, 0 (default): the eye's capture size. */
  int32_t canvas_width, canvas_height;
  /* Appended (struct_size). A stage's run that has not finished this long, or 20 times
     the measured time of a run if longer, ends the worker with DEPZ_E_ENGINE_STALLED
     (details "stage", "engine", "seconds", "limit_s"; a hung GPU driver): the run is
     cancelled without the caller waiting for it, last_error has it, the pipeline is no
     longer running and a get gives it. Default 30; < 0: never (Python None); 0 or NaN:
     refused. */
  double engine_stall_after_s;
} depz_pipeline_config_t;
```

### depz_pipeline_config_init

```c
static inline void depz_pipeline_config_init(depz_pipeline_config_t *c) {
  memset(c, 0, sizeof *c);
  c->struct_size = (uint32_t)sizeof *c;
  c->streams = 0;                          /* depth with stages, rectified without */
  c->max_output_queue = 4;
  c->pipeline_depth = 0;
  c->output_drop_policy = DEPZ_DROP_SOURCE_DEFAULT;
  c->photo_mode = DEPZ_SWITCH_DEFAULT;     /* off */
  c->recalibration = NULL;
  c->roi = NULL;
  c->disparity_offset_px = 0;
  c->mono_eye = DEPZ_EYE_DEFAULT;
  c->no_frames_after_s = 10.0;
  c->engine_stall_after_s = 30.0;
}
```

### depz_pipeline

```c
typedef struct depz_pipeline depz_pipeline;
```

### depz_stage

```c
typedef struct depz_stage depz_stage;
```

A stage of a pipeline (section Extensions; the depth stage: depth.h).

### depz_pipeline_create

```c
DEPZ_API depz_status depz_pipeline_create(depz_source *s, depz_stage *const *stages, size_t n_stages,
                                          const depz_pipeline_config_t *cfg, depz_pipeline **out);
```

A pipeline on a source with its stages, run in this order on every frame
(the depth stage: depth.h). n_stages 0: capture only - the raw eyes and, with
DEPZ_STREAM_RECTIFIED (its default), the eyes rectified by the calibration in
force onto canvas_width x canvas_height (else the eye's capture size), the
valid region of the canvas (none without a calibration: a program's own
source that gives none, an open-only build). Takes references to
the source and the stages. No I/O. cfg NULL: the defaults. Two stages of one
name: DEPZ_E_INVALID_ARGUMENT. What Python's InferenceRoi, PipelineConfig and DepthStage
refuse is DEPZ_E_INVALID_ARGUMENT with their message, details {}, in their order
(contracts/sdk/pipeline_config_vectors.json): a roi outside depz_roi_t's rule; streams
bits of no stream; max_output_queue < 1; pipeline_depth < 0; output_drop_policy,
photo_mode or mono_eye out of its enum; no_frames_after_s 0 or NaN; a canvas side < 1
(0 x 0: none); disparity_offset_px < 0; engine_stall_after_s 0 or NaN. Python: Pipeline(source, stages=[...]).

### depz_pipeline_start

```c
DEPZ_API depz_status depz_pipeline_start(depz_pipeline *p, depz_progress_event_fn progress, void *user);
```

Opens the source and prepares the stages (the depth stage warms its engine
up). Blocks. Once per pipeline: a second start, also after stop, is
DEPZ_E_INVALID_STATE. progress (NULL: the context's): DEPZ_PROGRESS_STEP_CAMERA while a camera or a
program's own source opens (none for a recording), then DEPZ_PROGRESS_STEP_PREPARE with
DEPZ_PROGRESS_DETAIL_WARMUP until the stages' first run is over (none without such a stage). A cancel
before the open leaves the source as it was; one during it takes effect when the open returns.

### depz_pipeline_get

```c
DEPZ_API depz_status depz_pipeline_get(depz_pipeline *p, int32_t timeout_ms, depz_frame **out);
```

The next frame, waiting up to timeout_ms (-1: no limit). Nothing within the
time: DEPZ_E_TIMEOUT. A finite source at its end with every frame taken:
DEPZ_E_END_OF_STREAM (the pipeline keeps running: Python's get() gives None
with at_eof set). Not running (before start, after stop):
DEPZ_E_INVALID_STATE. The source failed (a camera gone): its failure's code,
once the frames before it are taken. A live source that delivers no frames
(no_frames_after_s) is reopened once by the worker; a reopen that fails ends
the worker with its failure. Still no frame no_frames_after_s after the
reopen (or the reopen not finished in that time: a camera that sends
nothing can block its open), the pipeline gives up on it: with no limit
(-1) DEPZ_E_NO_FRAMES (details "seconds", "camera_resets") instead of
waiting for ever, until a frame comes again; with a limit DEPZ_E_TIMEOUT as before. One consumer only
(with depz_pipeline_wait_photo: see there). Python: get().

### depz_pipeline_request_photo

```c
DEPZ_API depz_status depz_pipeline_request_photo(depz_pipeline *p);
```

Photo mode (depz_pipeline_config_t.photo_mode, the pipeline control
"photo_mode"): the stages run only on request. Every other frame goes out
with its images only (a preview). Asks for the stages to run on the next
frame. That frame is the photo: its is_snapshot is set. Outside photo mode
it does nothing (the stages run on every frame). A pipeline without stages
never takes a photo. Requests made before the photo is taken ask for one
photo. Leaving photo mode withdraws the request. Returns at once; before
start, the first frame is the photo. Python: Pipeline.request_photo().

### depz_pipeline_wait_photo

```c
DEPZ_API depz_status depz_pipeline_wait_photo(depz_pipeline *p, int32_t timeout_ms, depz_frame **out);
```

The photo depz_pipeline_request_photo asked for: the next frame with
is_snapshot set. The preview frames before it are taken out of the queue and
released. timeout_ms covers the whole wait (-1: no limit). Once it has run
out (also with 0), DEPZ_E_TIMEOUT comes before another frame is taken.
Otherwise the statuses are depz_pipeline_get's: DEPZ_E_END_OF_STREAM,
DEPZ_E_INVALID_STATE (not running) or the source's failure. Outside photo
mode no frame is a photo: use depz_pipeline_get. Python:
Pipeline.wait_photo(timeout), which gives None where this gives
DEPZ_E_TIMEOUT, DEPZ_E_END_OF_STREAM or DEPZ_E_INVALID_STATE.
depz_pipeline_get and depz_pipeline_wait_photo take from one queue:
together they are the pipeline's one consumer; called at once from two
threads, each frame goes to exactly one of them.

### depz_pipeline_stop

```c
DEPZ_API depz_status depz_pipeline_stop(depz_pipeline *p);
```

Closes the source and stops the SDK's threads of this pipeline. After it
returns no SDK thread touches the pipeline, its source or its stages: the
stages' runs in flight end first. A model's run on its engine's threads is
waited for; a run not started yet and a program's stage's run are cancelled;
an own model's run is cancelled and not waited for (its callbacks may need
the thread that calls stop; the model's own run thread cancels it when its
wait returns). A web copy of a correction not sent yet stays in memory
(depth 1) and is caught up from the camera at the next start. Frames still
held stay valid. The SDK's threads are joined, not left to end later; the
exceptions, as in the reference: a worker wedged in its source's grab (a
camera that never returns a frame) or waiting for an engine's run is given
up after 5 s - stop returns (a warning), the worker keeps the library loaded
and ends on its own (the source closed when the grab comes back, the run
waited for up to 60 s in all). A stop does not wait for a reopen whose open
hangs (depz_pipeline_reset_camera_source, also the worker's automatic one:
no_frames_after_s): it stops everything (the worker, a recording, the
recalibration) save the source's close, which the reopen does when its open
returns (a close under the open would race it); the last release still
waits for that open. From a callback on the pipeline's own worker (a
stage's, a source's) it asks for the stop and returns at once: the worker
ends after the callback, and the rest is done on another thread. A later
stop from another thread, and the last release, wait for that end, each at
most those 5 s: a worker still in its callback then is given up as above,
and keeps the pipeline until the callback returns. From a callback inside
depz_pipeline_start (progress, a stage's warmup or prepare, a source's open)
it returns at once too, and that start ends with DEPZ_E_ABORTED. Inside a
fan-out callback of its source (depz_source_add_fanout): DEPZ_E_INVALID_STATE,
nothing stopped.

### depz_pipeline_release

```c
DEPZ_API void depz_pipeline_release(depz_pipeline *p);
```

The last reference's release stops a running pipeline (depz_pipeline_stop)
and waits for a reset under way (depz_pipeline_reset_camera_source past its
limit): when it returns, no thread of the pipeline runs (save a worker given
up as above). From a callback on the pipeline's own worker (a stage's, a
source's) or a fan-out callback of its source it returns at once, and the pipeline ends on another thread.

### depz_pipeline_reset_camera_source

```c
DEPZ_API depz_status depz_pipeline_reset_camera_source(depz_pipeline *p, int32_t timeout_ms, int32_t *reopened);
```

Closes the running pipeline's live source and opens it again in place (a
wedged camera: the UVC auto-exposure fault that only a replug ends). The
worker runs on: it gets no frames during the reopen. A reopen that fails
is tried once more after 0.5 s; then its failure is returned:
DEPZ_E_CAMERA_NOT_FOUND, DEPZ_E_CAMERA_BUSY,
DEPZ_E_CAMERA_PERMISSION_DENIED, DEPZ_E_USB_BANDWIDTH (the source stays
closed, the worker runs without frames: no_frames). Before start, after
stop or on a source that is not live (a replay): DEPZ_OK with reopened 0,
nothing touched, as in the reference. Blocks up to timeout_ms (-1: no
limit); then DEPZ_E_TIMEOUT, the reopen going on (its end is the source's
state: frames again, or none). A call while a reset is under way (also one
past its limit) starts no second close and reopen: it waits, within its
own timeout_ms, for that one's end and gives its result. depz_pipeline_stop
does not wait for a reset under way (the reset closes the source when its
open returns: see there; the open runs without the pipeline's lock, so the
pipeline's other calls answer meanwhile); the last reference's depz_pipeline_release does
(bounded by the open's own time: no thread of the reset outlives the
release). \*reopened (may be NULL):
1 when the source was opened again. Python: Pipeline.reset_camera_source()
(no limit).

### depz_pipeline_last_error

```c
DEPZ_API depz_status depz_pipeline_last_error(depz_pipeline *p, depz_error_t *out);
```

The last problem of a running pipeline (no_frames, capture_stopped, ...):
out->code DEPZ_OK when none. Python: last_error.

### depz_depth_scale_kind

```c
typedef int32_t depz_depth_scale_kind;
enum {
  DEPZ_DEPTH_SCALE_METRIC = 0,       /* metres: a stereo model, a metric monocular model (Metric3D
                                        with the canvas's focal length), or no depth stage */
  DEPZ_DEPTH_SCALE_RELATIVE = 1,     /* the right order, no metres: Depth Anything at its defaults,
                                        Metric3D on a canvas without a focal length */
  DEPZ_DEPTH_SCALE_USER_SCALED = 2   /* a monocular model whose depth_scale / depth_offset are not
                                        their defaults (depz_depth_stage_fit_scale, or set) */
};
```

What the depth a pipeline delivers is now. Python: PipelineInfo.depth_scale_kind,
"metric" / "relative" / "user_scaled".

### depz_eyes_view

```c
typedef int32_t depz_eyes_view;
enum {
  DEPZ_EYES_VIEW_UNKNOWN = 0,
  DEPZ_EYES_VIEW_COMMON = 1,
  DEPZ_EYES_VIEW_NO_COMMON_POINTS = 2
};
```

Whether a stereo pipeline's two eyes see anything in common. UNKNOWN: no stereo depth
stage, too few looks yet (four, a second apart), no fresh frame, or a scene that does not let it
be judged - a bare wall, a pattern that repeats along the row: depth may well be right there.
NO_COMMON_POINTS: a lens is covered, it is dark, or everything is nearer than nearest_m; the depth
shown now is a guess. Python: PipelineInfo.eyes_view, the word in lower case.

### depz_pipeline_info_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t is_running;
  char model[48];                /* model slug */
  char variant[48];              /* native only: the variant the model was built with (the
                                    reference's PipelineInfo has no variant yet) */
  char engine[48];               /* the engine it runs on */
  int32_t input_width, input_height;  /* the depth model's input, else the canvas's; before the
                                    first canvas, the size it will have: a stage's request, the
                                    configuration's canvas size, one eye of the open source, else
                                    the active calibration's image size (Python: input_size) */
  uint32_t streams;              /* DEPZ_STREAM_* bits in force */
  int32_t has_roi;
  double roi_x, roi_y, roi_w, roi_h;  /* the region in force, when has_roi */
  int32_t roi_frame_width;
  /* The intrinsics of the images it delivers now (as depz_frame_info_t's); 0 until
   * the pipeline has placed its first frame (started) or for a source without a
   * calibration. Python: PipelineInfo.canvas_intrinsics. */
  int32_t has_canvas_intrinsics;
  double canvas_intrinsics_fx, canvas_intrinsics_fy, canvas_intrinsics_cx, canvas_intrinsics_cy;
  /* Appended (struct_size): the model's display name, as the depth stage's info names it
   * ("SGBM (360x640)", "lite-any-stereo on onnx-cpu"); "" without a model. Python:
   * PipelineInfo.model_label; depz_inference_info_t.label). Cut to fit. */
  char model_label[128];
  /* Appended (struct_size): 1 when the depth stage runs a monocular model on a source with
   * two eyes, so the stage's control mono_eye chooses the eye it sees; 0 otherwise (a stereo
   * model, or a source of one eye, where mono_eye is ignored). Python:
   * PipelineInfo.mono_eye_applies. */
  int32_t mono_eye_applies;
  /* Appended (struct_size): what its depth is now (DEPZ_DEPTH_SCALE_*). Python:
   * PipelineInfo.depth_scale_kind. */
  depz_depth_scale_kind depth_scale_kind;
  /* Appended (struct_size): the depth model's disparity ceiling, in its input's pixels
   * (depz_inference_info_t.max_disparity_px); 0: none - a model without a fixed ceiling (a
   * monocular one, a classical matcher), or no depth stage. Python:
   * PipelineInfo.max_disparity_px (None: 0). */
  double max_disparity_px;
  /* Appended (struct_size): 1 when the depth model was verified with a disparity offset
   * (depz_inference_info_t.disparity_offset_verified); 0 otherwise or without a depth
   * stage. Python: PipelineInfo.disparity_offset_verified. */
  int32_t disparity_offset_verified;
  /* Appended (struct_size): how the rectified frame is fitted into the canvas: the
   * calibration in force's control canvas_fit_mode ("fit-with-padding-middle", ...); "" for
   * a pipeline whose source has no calibration yet. Python: PipelineInfo.canvas_fit_mode. */
  char canvas_fit_mode[48];
  /* Appended (struct_size): the filters of the depth stage's chain, in its order
   * (depz_pipeline_filter_at); 0 without a depth stage. Python: len(PipelineInfo.filters). */
  int32_t filter_count;
  /* Appended (struct_size): where the rectified eye sits in the canvas: depz_canvas_layout_t's
   * fields (as depz_calibration_canvas_layout gives them for depz_pipeline_calibration), when
   * has_canvas_layout; 0 until the pipeline has placed its first frame (started), as
   * has_canvas_intrinsics. Python: PipelineInfo.canvas_layout (None: 0). */
  int32_t has_canvas_layout;
  double canvas_layout_scale;
  int32_t canvas_layout_valid_w, canvas_layout_valid_h;
  int32_t canvas_layout_pad_x, canvas_layout_pad_y;
  int32_t canvas_layout_eye_w, canvas_layout_eye_h;
  int32_t canvas_layout_frame_x, canvas_layout_frame_y, canvas_layout_frame_w, canvas_layout_frame_h;
  int32_t canvas_layout_right_shift_px;
  depz_eye canvas_layout_eye;
  int32_t canvas_layout_canvas_width, canvas_layout_canvas_height;
  int32_t canvas_layout_is_view;
  int32_t canvas_layout_is_border_replicate;
  /* Appended (struct_size): whether the two eyes see anything in common (DEPZ_EYES_VIEW_*),
   * from a look once a second at the pictures a stereo depth model gets: what to tell the
   * user when a lens is covered, it is dark or things are nearer than nearest_m. The depth
   * itself does not change with it. Python: PipelineInfo.eyes_view. */
  depz_eyes_view eyes_view;
  /* Appended (struct_size): nothing nearer than this has a depth, metres: the model's
   * disparity ceiling (max_disparity_px, moved by the disparity offset) at this camera's
   * focal length and baseline; 0: not known (no ceiling, a wide-angle window, not started).
   * Python: PipelineInfo.nearest_m (None: 0). */
  double nearest_m;
} depz_pipeline_info_t;
```

### depz_pipeline_info

```c
DEPZ_API depz_status depz_pipeline_info(depz_pipeline *p, depz_pipeline_info_t *out);
```

### depz_pipeline_filter_t

```c
typedef struct {
  uint32_t struct_size;
  char slug[48];                 /* its id: "reliability", "speckle", ... */
  char label[128];               /* a short English name (data; the slug when it has none) */
  char operates_on[16];          /* "disparity" (before depth), "depth" (after) or "point_cloud" */
} depz_pipeline_filter_t;
```

One filter of a pipeline's depth stage's chain. Python: FilterInfo; its controls are
the scope DEPZ_SCOPE_FILTER with the slug.

### depz_pipeline_filter_at

```c
DEPZ_API depz_status depz_pipeline_filter_at(depz_pipeline *p, int32_t i, depz_pipeline_filter_t *out);
```

Filter i of the chain (depz_pipeline_info_t.filter_count), as of the call. i out of
range (also without a depth stage): DEPZ_E_INVALID_ARGUMENT. Python: PipelineInfo.filters[i].

### depz_pipeline_source_info

```c
DEPZ_API depz_status depz_pipeline_source_info(depz_pipeline *p, depz_source_info_t *out);
```

See [`depz_pipeline_filter_at`](#depz_pipeline_filter_at).

### depz_pipeline_metrics_t

```c
typedef struct {
  uint32_t struct_size;
  double camera_fps, inference_fps;
  int64_t camera_drops, output_drops;
  double camera_drops_per_s, output_drops_per_s;
  int64_t decode_p50_us, rectify_p50_us, inference_p50_us, inference_p95_us;
  int64_t postprocess_p50_us, worker_loop_p50_us, worker_loop_p95_us;
  int64_t inference_in_flight;   /* engine runs under way (0 without stages) */
} depz_pipeline_metrics_t;
```

Python: PipelineMetrics.

### depz_pipeline_metrics

```c
DEPZ_API depz_status depz_pipeline_metrics(depz_pipeline *p, depz_pipeline_metrics_t *out);
```

See [`depz_pipeline_metrics_t`](#depz_pipeline_metrics_t).

### depz_pipeline_set_streams

```c
DEPZ_API depz_status depz_pipeline_set_streams(depz_pipeline *p, uint32_t streams, int32_t cascade);
```

Streams on or off while it runs. Off is refused while a stream on depends
on it (DEPZ_E_INVALID_ARGUMENT) unless cascade is nonzero.

### depz_pipeline_calibration

```c
DEPZ_API depz_status depz_pipeline_calibration(depz_pipeline *p, depz_calibration **out);
```

The calibration in force now (with its correction): a snapshot. From the
pipeline's creation on, started or not (before the first frame: the
source's base calibration; once a frame was placed, with the canvas on it:
depz_calibration_canvas_layout gives where the eye sits). DEPZ_E_UNAVAILABLE:
the source has none (a program's own source without one) or the build has no closed
part. Python: Pipeline.active_calibration.

### depz_pipeline_set_calibration

```c
DEPZ_API depz_status depz_pipeline_set_calibration(depz_pipeline *p, const depz_calibration *cal);
```

Rectifies with cal from now on (the source's own calibration is left as it
is). It is the calibration recalibration corrects from then on, starting
from no correction, and a camera's stored correction no longer applies to
it (nothing is written to the camera or the web). A recording notes the
change with its next frame. The pipeline's calibration controls take cal's
values. The pipeline keeps its own reference: the caller may release cal at
once. A running pipeline applies it between two frames; one not running
(not started yet, or stopped) at once, and returns DEPZ_OK. Refused, with
nothing changed: DEPZ_E_INVALID_ARGUMENT for a NULL p or cal and for a mono
calibration on a stereo source ("a stereo source needs a stereo
calibration"); a stereo calibration of another size is taken and scaled to
the source. On a running pipeline, as every command between frames:
DEPZ_E_TIMEOUT when the worker did not take it in time (withdrawn, never
applied later), DEPZ_E_INVALID_STATE when the pipeline stopped before it
was applied. Python: Pipeline.set_calibration.

### depz_pipeline_apply_correction

```c
DEPZ_API depz_status depz_pipeline_apply_correction(depz_pipeline *p, double pitch, double roll, double yaw,
                                                    double ty);
```

Corrects the source's calibration by a correction: the right eye's turns and
its move up or down as an angle of the baseline, radians (depz_recal_status_t's
correction\_\* terms). Absolute against the source's calibration, so applying
it twice changes nothing. Extrinsics only. Like depz_pipeline_set_calibration,
the result is what recalibration corrects from then on, and a pipeline not
running takes it at once. Refused, with nothing changed:
DEPZ_E_INVALID_ARGUMENT for a NULL p and for a term that is not a finite
number ("the correction's terms must be finite numbers");
DEPZ_E_UNAVAILABLE without a stereo calibration of the source ("a correction
needs a stereo calibration"); on a running pipeline DEPZ_E_TIMEOUT /
DEPZ_E_INVALID_STATE as depz_pipeline_set_calibration. Python:
Pipeline.apply_correction(Correction).

## Recordings

### depz_recording_options_t

```c
typedef struct {
  uint32_t struct_size;
  const char *camera_controls_json;  /* {name: value} the file starts with; NULL:
                                        as the camera reports them. Copied. */
} depz_recording_options_t;
```

A pipeline's recording: the MKV of contracts/recording/FORMAT.md (schema 6),
written by the SDK on its own thread (c_api.md section 9a). Python:
pipeline.recording.start / stop / pause / resume / status / capture_still
(the Recording handle).

### depz_recording_options_init

```c
static inline void depz_recording_options_init(depz_recording_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
  o->camera_controls_json = NULL;
}
```

See [`depz_recording_options_t`](#depz_recording_options_t).

### depz_recording_result_t

```c
typedef struct {
  uint32_t struct_size;
  char path[4096];
  int64_t frames;
  int64_t bytes;                 /* the camera's frames' bytes (not the file's size) */
  double duration_s;             /* recorded time, first to last frame, by their times */
  int64_t dropped;               /* frames the writer could not keep up with */
  int32_t width, height;
  char capture_mode[48];
  int32_t has_error;
  char error[256];               /* the writer's failure, when has_error */
} depz_recording_result_t;
```

Python: RecordingResult.

### depz_recording_status_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t is_recording;
  char path[4096];               /* "" when idle */
  int64_t frames_written;
  int64_t bytes_written;         /* the camera's frames' bytes so far */
  int64_t dropped;
  double duration_s;             /* first frame to the latest, by their times */
  int32_t is_paused;
  int32_t width, height;
  char capture_mode[48];
  int32_t has_error;
  char error[256];
} depz_recording_status_t;
```

Python: RecordingStatus. Idle (nothing recorded; Python's status() is
None): all zero, path "".

### depz_recording_start

```c
DEPZ_API depz_status depz_recording_start(depz_pipeline *p, const char *path,
                                          const depz_recording_options_t *opt);
```

Starts recording what the pipeline's source delivers, the camera's own
bytes, on a running pipeline (else DEPZ_E_INVALID_STATE): a live camera's, a
recording's, a program's own source that gives them (else
DEPZ_E_UNAVAILABLE). One recording per
pipeline at a time: DEPZ_E_INVALID_STATE. opt NULL: the defaults; its
struct_size below the first version's: DEPZ_E_UNSUPPORTED_VERSION.

### depz_recording_stop

```c
DEPZ_API depz_status depz_recording_stop(depz_pipeline *p, depz_recording_result_t *out);
```

Finishes the file. out may be NULL. Not recording: DEPZ_E_INVALID_STATE.

### depz_recording_pause

```c
DEPZ_API depz_status depz_recording_pause(depz_pipeline *p);
```

Stop writing frames, keeping the file open, and write them again. Nothing
being recorded: DEPZ_OK, nothing done (as the reference).

### depz_recording_resume

```c
DEPZ_API depz_status depz_recording_resume(depz_pipeline *p);
```

See [`depz_recording_pause`](#depz_recording_pause).

### depz_recording_status

```c
DEPZ_API depz_status depz_recording_status(depz_pipeline *p, depz_recording_status_t *out);
```

See [`depz_recording_pause`](#depz_recording_pause).

### depz_recording_capture_still

```c
DEPZ_API depz_status depz_recording_capture_still(depz_pipeline *p, const char *path, int32_t timeout_ms,
                                                  depz_recording_result_t *out);
```

A recording of one frame: the next frame the source delivers, waiting up
to timeout_ms (-1: until a frame comes, the pipeline stops or its source
ends; below -1: DEPZ_E_INVALID_ARGUMENT). No frame in time: DEPZ_OK with
frames 0 (the file holds none). A recording that runs: DEPZ_E_INVALID_STATE.
out may be NULL.

### depz_source_recording_tracks_json

```c
DEPZ_API depz_status depz_source_recording_tracks_json(const depz_source *s, char *buf, size_t cap,
                                                       size_t *needed);
```

A recording source's tracks as JSON {title: [[pts_us, packet], ...]}
(Python: MkvSource.recording_tracks(); "{}" before depz_source_open), and
the camera.json record it carries (Python: MkvSource.embedded_camera_info;
"null" without one). Not a recording: DEPZ_E_INVALID_ARGUMENT. Text:
section 4 (buf, cap, needed).

### depz_source_embedded_camera_json

```c
DEPZ_API depz_status depz_source_embedded_camera_json(const depz_source *s, char *buf, size_t cap,
                                                      size_t *needed);
```

See [`depz_source_recording_tracks_json`](#depz_source_recording_tracks_json).

## Replay

### depz_replay_info_t

```c
typedef struct {
  uint32_t struct_size;
  depz_replay_mode replay_mode;
  int32_t loop;                  /* rewinds at its end (depz_source_replay_set_loop) */
  int64_t frame_count;           /* the frames of the file's frame index */
  int64_t duration_us;           /* the container's duration; 0 when it says none */
  double fps_measured;           /* the rate of the frame index; NaN with fewer than 2 frames */
  double fps_target;             /* the rate the recorded capture mode declares (30 without one) */
  int64_t current_frame;         /* the frame index of the position (the frame handed out
                                    last, or a seek's target); -1 before the first */
  int32_t is_paused;             /* paused, also when its end paused it */
  int32_t at_eof;                /* played to its end without loop; 0 again after a seek or step */
  /* Appended (struct_size), known at depz_source_open (before: "" and 0):
     Python: MkvSource.mode_slug (its CAPTURE_MODE tag; "": None) and
     eye_rotations_deg / eyes_swapped (the eye layout of the camera, by the recorded
     serial and firmware). stream_width / stream_height: always filled once open, the frames as
     stored, before the eyes are turned; a binding gives them as Python's capture_size
     only when an eye is turned (None otherwise: the delivered size). */
  char mode_slug[64];
  int32_t eye_rotations_deg[2];
  int32_t eyes_swapped;
  int32_t stream_width, stream_height;
  /* Appended (struct_size): one eye per frame, also before depz_source_open (the
     record is read with the source): the recorded capture mode's (its CAPTURE_MODE
     slug without "/stereo": a mono camera, or a one-eye mode of a stereo camera,
     whose calibration has two eyes), else the calibration's (one camera). Once
     open, depz_source_info's is_stereo says the same. Python: MkvSource.is_mono. */
  int32_t is_mono;
} depz_replay_info_t;
```

A recording source: what the file says and where its replay is, asked
without a grab, from any thread. Python: MkvSource.frame_count,
duration_us, fps_measured, fps_target, at_eof, is_paused, loop,
replay_mode. Before depz_source_open: the file's index is not read yet
(frame_count 0, fps_measured NaN, duration_us 0). Not a recording:
DEPZ_E_INVALID_ARGUMENT.

### depz_source_replay_info

```c
DEPZ_API depz_status depz_source_replay_info(const depz_source *s, depz_replay_info_t *out);
```

See [`depz_replay_info_t`](#depz_replay_info_t).

### depz_source_recorded_camera_controls_json

```c
DEPZ_API depz_status depz_source_recorded_camera_controls_json(const depz_source *s, char *buf, size_t cap,
                                                               size_t *needed);
```

The camera controls and the pipeline settings a recording source holds at its
position (the frame handed out last, or a seek's or a step's target), as JSON
objects: its camera_controls track's packet in force ({name: value}) and its
pipeline track's ({"mono_eye": ...}); "{}" before the first packet and before
depz_source_open. Python: MkvSource.recorded_camera_controls /
recorded_pipeline. Callable while a pipeline runs on the source: the packet in
force at the source's position at the call (it moves with the worker). Not a
recording: DEPZ_E_INVALID_ARGUMENT. Text: section 4 (buf, cap, needed).

### depz_source_recorded_pipeline_json

```c
DEPZ_API depz_status depz_source_recorded_pipeline_json(const depz_source *s, char *buf, size_t cap,
                                                        size_t *needed);
```

See [`depz_source_recorded_camera_controls_json`](#depz_source_recorded_camera_controls_json).

### depz_source_base_calibration

```c
DEPZ_API depz_status depz_source_base_calibration(const depz_source *s, depz_calibration **out);
```

The calibration of a recording source: its base (the camera.json record's,
known before open) or the one in force at its position (the track's packet
at the frame handed out last or a seek's target; the base before). A live
camera: its base calibration for both. A snapshot (a reference the caller
releases). DEPZ_E_UNAVAILABLE: the source has none (a recording without a
calibration, a program's own source that gives none) or the build has no closed part.
Python: MkvSource.base_calibration / active_calibration (None).

### depz_source_active_calibration

```c
DEPZ_API depz_status depz_source_active_calibration(const depz_source *s, depz_calibration **out);
```

See [`depz_source_base_calibration`](#depz_source_base_calibration).

### depz_source_replay_pause

```c
DEPZ_API depz_status depz_source_replay_pause(depz_source *s);
```

Replay control of a recording source (Python: MkvSource.pause, resume,
seek_relative_us, step_one_forward / step_one_backward, the loop setter).
The rules (the reference's, contracts/sdk/porting.md "N8b"):
 - pause: no frame is handed out until resume; a realtime replay drops the
   frame waiting in its slot. A paused grab gives DEPZ_E_TIMEOUT (after at
   most 50 ms for an every-frame replay). Before open too: the source, or a
   pipeline started on it, opens paused. A close ends a pause.
 - resume: plays on from the position; pacing starts again from there (no
   catching up on the time paused). At the end, without a seek: nothing more.
 - seek (to the frame at or before pts_us; seek_frame: exactly that frame of
   the index) and step (+1 / -1 from the position: nothing at the last frame
   forward or the first backward): at_eof is cleared and a paused replay
   hands out exactly the one frame it lands on. Playing, it plays on from
   there. Step and seek_frame without a frame index (an empty file):
   DEPZ_E_INVALID_STATE; seek_frame outside the index:
   DEPZ_E_INVALID_ARGUMENT.
 - the end of a file that does not loop pauses the replay (is_paused and
   at_eof); a realtime replay keeps its last frame for the next grab.
 - loop: at the end it starts again at the first frame. The wrap is no
   seek: a pause lets no frame through. A file without frames ends.
Not open: DEPZ_E_INVALID_STATE (but pause and resume). Not a recording: DEPZ_E_INVALID_ARGUMENT.
Callable while a pipeline runs on the source, but then the pipeline's
depz_replay\_\* calls are the ones to use (they keep its queue in step).

### depz_source_replay_resume

```c
DEPZ_API depz_status depz_source_replay_resume(depz_source *s);
```

See [`depz_source_replay_pause`](#depz_source_replay_pause).

### depz_source_replay_seek_us

```c
DEPZ_API depz_status depz_source_replay_seek_us(depz_source *s, int64_t pts_us);
```

See [`depz_source_replay_pause`](#depz_source_replay_pause).

### depz_source_replay_seek_frame

```c
DEPZ_API depz_status depz_source_replay_seek_frame(depz_source *s, int64_t frame);
```

See [`depz_source_replay_pause`](#depz_source_replay_pause).

### depz_source_replay_step

```c
DEPZ_API depz_status depz_source_replay_step(depz_source *s, int32_t direction);  /* +1 or -1 */
```

+1 or -1

See [`depz_source_replay_pause`](#depz_source_replay_pause).

### depz_source_replay_set_loop

```c
DEPZ_API depz_status depz_source_replay_set_loop(depz_source *s, int32_t loop);
```

See [`depz_source_replay_pause`](#depz_source_replay_pause).

### depz_replay_pause

```c
DEPZ_API depz_status depz_replay_pause(depz_pipeline *p);
```

A pipeline's replay (Python: pipeline.replay, the Replay handle; None for a
live camera, here DEPZ_E_INVALID_ARGUMENT). pause / resume act on the
source at once. seek and step need a running pipeline
(DEPZ_E_INVALID_STATE) and run on its worker between two frames: a seek
drops the frames in the output queue, tells every stage the frames lost
their continuity (depz_stage_vtable_t.reset) and numbers the frames from 1
again; a step keeps the queue and the stages' state. Both clear at_eof.
pts_us below 0 is 0.

### depz_replay_resume

```c
DEPZ_API depz_status depz_replay_resume(depz_pipeline *p);
```

See [`depz_replay_pause`](#depz_replay_pause).

### depz_replay_seek_us

```c
DEPZ_API depz_status depz_replay_seek_us(depz_pipeline *p, int64_t pts_us);
```

See [`depz_replay_pause`](#depz_replay_pause).

### depz_replay_seek_frame

```c
DEPZ_API depz_status depz_replay_seek_frame(depz_pipeline *p, int64_t frame);
```

See [`depz_replay_pause`](#depz_replay_pause).

### depz_replay_step

```c
DEPZ_API depz_status depz_replay_step(depz_pipeline *p, int32_t direction);  /* +1 or -1 */
```

+1 or -1

See [`depz_replay_pause`](#depz_replay_pause).

### depz_replay_status_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t is_paused;
  int32_t at_eof;
} depz_replay_status_t;
```

Python: Replay.is_paused, Replay.at_eof (the recording played to its end
and every frame of it taken out of the pipeline).

### depz_replay_status

```c
DEPZ_API depz_status depz_replay_status(depz_pipeline *p, depz_replay_status_t *out);
```

See [`depz_replay_status_t`](#depz_replay_status_t).

## Controls

### depz_scope

```c
typedef int32_t depz_scope;
enum {
  DEPZ_SCOPE_PIPELINE = 1,
  DEPZ_SCOPE_INFERENCE = 2,
  DEPZ_SCOPE_CALIBRATION = 3,
  DEPZ_SCOPE_CAMERA = 4,
  DEPZ_SCOPE_FILTER = 5,         /* with the filter's slug */
  DEPZ_SCOPE_STAGE = 7,          /* with the stage's name */
  DEPZ_SCOPE_VIEW = 8            /* a wide-angle calibration's view window (base/view.h); a
                                    pinhole calibration: DEPZ_E_NOT_FOUND */
};
```

Who a control belongs to.

### depz_control_type

```c
typedef int32_t depz_control_type;
enum {
  DEPZ_CONTROL_INT = 1,
  DEPZ_CONTROL_FLOAT = 2,
  DEPZ_CONTROL_BOOL = 3,
  DEPZ_CONTROL_ENUM = 4          /* one of its members */
};
```

### depz_control_t

```c
typedef struct {
  uint32_t struct_size;
  char name[48];                 /* the identifier within its owner */
  char label[64];
  char unit[8];                  /* "px", "m", "%"; "" unitless */
  depz_control_type type;
  int32_t is_text;               /* an enum of words: the *_text fields hold the values */
  double min, max, step;         /* NaN when not bounded or not stepped */
  double value;                  /* the current value */
  char value_text[48];
  double default_value;
  char default_text[48];
  int32_t enum_count;            /* members of an enum control */
  int32_t writable;
  int32_t has_value;             /* 0: value unknown (Python None: a camera control that
                                  * could not be read, a description without a camera) */
  int32_t has_default;           /* 0: no default (Python None) */
  char auto_companion[48];       /* the automatic switch that gates it; "" none */
  int32_t updatable_by_auto;     /* its value moves while that switch is on */
} depz_control_t;
```

A control: data. Python: Control (one type field instead of kind and
value_type). label: a short noun, data; a program may word its own.
A value is a number for int, float, bool (0 / 1) and the members of a
numeric enum; text for an enum whose members are words ("continuous").

### depz_enum_member_t

```c
typedef struct {
  uint32_t struct_size;
  double value;
  char value_text[48];           /* when the control is_text */
  char label[64];
} depz_enum_member_t;
```

### depz_camera_family_controls_count

```c
DEPZ_API depz_status depz_camera_family_controls_count(const char *camera_family, size_t *n);
```

The controls of a camera family on this system (Python: camera_family_controls,
and CameraInfo.controls by depz_camera_info's camera_family): names, ranges,
defaults, automatic switches; has_value 0. Where the SDK runs the family's automatic
exposure its six rows too (below), with the exposures of the family's default mode; an
open camera's own list has those of the mode it runs in. An unknown family has none.

### depz_camera_family_control_at

```c
DEPZ_API depz_status depz_camera_family_control_at(const char *camera_family, size_t i,
                                                   depz_control_t *out);
```

See [`depz_camera_family_controls_count`](#depz_camera_family_controls_count).

### depz_camera_family_control_enum_member

```c
DEPZ_API depz_status depz_camera_family_control_enum_member(const char *camera_family,
                                                            const char *name, size_t i,
                                                            depz_enum_member_t *out);
```

See [`depz_camera_family_controls_count`](#depz_camera_family_controls_count).

### depz_controls_count

```c
DEPZ_API depz_status depz_controls_count(depz_pipeline *p, depz_scope sc, const char *filter_slug,
                                         size_t *n);
```

filter_slug: the filter for DEPZ_SCOPE_FILTER, the stage's name for
DEPZ_SCOPE_STAGE, else NULL. The controls of a scope do not change while
the pipeline exists.
DEPZ_SCOPE_CAMERA (Python: controls("camera")): a live camera's controls with
the values read from the device now (has_value 0 for one that could not be
read; none while the source is not open or gave no control handle); a
replay's with the values recorded at the frame played last; a program's
source's those its vtable's camera_control\_\* give (none without them).
depz_control_get of a name the camera does not have:
DEPZ_OK with has_value 0. depz_control_set_number writes the device at once,
the value as a whole number (truncated; the exposure limits below: as given):
depz_control_get reads it back;
DEPZ_E_UNAVAILABLE when the camera refuses it or the source has no control
handle (a replay).

The SDK's automatic exposure (contracts/auto-exposure/FORMAT.md). Where the SDK
runs a camera's automatic itself, `auto_exposure` 3 is that automatic (1: manual,
as ever) and seven more rows are in the camera's controls; a camera without these
rows runs its own automatic, and writing one of the names is DEPZ_E_UNAVAILABLE:

```text
  exposure_ms       the exposure in ms (`exposure` has a scale of the camera's own):
                    readable always, written in manual exposure only
  exposure_min_ms   the shortest exposure of the automatic, ms; 0: no limit
  exposure_max_ms   the longest; 0: as long as the frame allows. These three are
                    enums of the exposures this mode has; a write takes any number
                    from 0 to 80 (a fraction too, not truncated) and
                    depz_control_get gives the step in force, never 0
  gain_min          the smallest value of `gain` it uses; 0: none. The same value in
                    gain_min and gain_max, above 0, locks the gain: only the exposure
                    follows the light, to within half a step of it; at its ends the
                    picture gets dark or bright. Above gain_max it is
                    DEPZ_E_INVALID_ARGUMENT, as gain_max below it, and nothing changes;
                    both in one depz_controls_set_many_json go in the order that works
  gain_max          the largest value of `gain` it uses (the row's max: the last useful)
  exposure_priority 0 low_noise: exposure first, then gain; 1 low_blur: gain first
  exposure_lock     1: exposure and gain stay as they are
```

While the automatic runs a write of `exposure`, `exposure_ms` or `gain` is
DEPZ_E_UNAVAILABLE. The
exposure and gain of each frame: depz_frame_timing. Three ready sets:
EXPOSURE_LOW_NOISE, EXPOSURE_LOW_BLUR and EXPOSURE_LOW_LIGHT of depz.hpp (their
values with depz_controls_set_many_json: auto_exposure 3, exposure_min_ms 0,
exposure_max_ms 0 / 10 / 80, gain_min 0, gain_max 95, exposure_priority 0 / 1 / 0).

### depz_controls_at

```c
DEPZ_API depz_status depz_controls_at(depz_pipeline *p, depz_scope sc, const char *filter_slug,
                                      size_t i, depz_control_t *out);
```

See [`depz_controls_count`](#depz_controls_count).

### depz_control_get

```c
DEPZ_API depz_status depz_control_get(depz_pipeline *p, depz_scope sc, const char *filter_slug,
                                      const char *name, depz_control_t *out);
```

See [`depz_controls_count`](#depz_controls_count).

### depz_control_enum_member

```c
DEPZ_API depz_status depz_control_enum_member(depz_pipeline *p, depz_scope sc,
                                              const char *filter_slug, const char *name, size_t i,
                                              depz_enum_member_t *out);
```

See [`depz_controls_count`](#depz_controls_count).

### depz_control_set_number

```c
DEPZ_API depz_status depz_control_set_number(depz_pipeline *p, depz_scope sc,
                                             const char *filter_slug, const char *name,
                                             double value);
```

Sets a control; the value is coerced (clamped, snapped): depz_control_get
gives the value in force. \_text for an enum of words, \_number otherwise.

### depz_control_set_text

```c
DEPZ_API depz_status depz_control_set_text(depz_pipeline *p, depz_scope sc,
                                           const char *filter_slug, const char *name,
                                           const char *value);
```

See [`depz_control_set_number`](#depz_control_set_number).

### depz_controls_set_many_json

```c
DEPZ_API depz_status depz_controls_set_many_json(depz_pipeline *p, depz_scope sc,
                                                 const char *filter_slug, const char *values_json,
                                                 char *refused_json, size_t cap, size_t *needed);
```

Several controls (Python: ControlSet.set_many): values_json an object
{name: value}. The names not applied go into the buffer as a JSON array
("[]": all were; section 4: buf, cap, needed). The camera's order is the one a
camera needs: the automatic switches first, then the rest in the camera's own
order, unknown names last; a control that already reads the value asked for is
not written again.
An action, not a getter: call once with a buffer sized from the input (the
refused names are a subset of those given, or of the scope's list); a
too-small buffer means the values were applied and the list is lost
(DEPZ_E_INVALID_ARGUMENT, needed set); never call again to learn the size.

### depz_controls_reset

```c
DEPZ_API depz_status depz_controls_reset(depz_pipeline *p, depz_scope sc, const char *filter_slug,
                                         char *refused_json, size_t cap, size_t *needed);
```

Every control of the scope back to its default; the names not applied as with
depz_controls_set_many_json. The camera (UVC cameras keep their settings across
a replug): the automatic switches off first, then every other control to its
default, then the switches to theirs.
An action, not a getter: call once with a buffer sized from the input (the
refused names are a subset of those given, or of the scope's list); a
too-small buffer means the values were applied and the list is lost
(DEPZ_E_INVALID_ARGUMENT, needed set); never call again to learn the size.

### depz_source_controls_count

```c
DEPZ_API depz_status depz_source_controls_count(depz_source *s, size_t *n);
```

A source's own camera controls (Python: CameraSource.list_camera_controls,
CameraSource.camera_controls get / set; MkvSource.list_camera_controls), with or
without a pipeline on the source: the same as DEPZ_SCOPE_CAMERA of a pipeline on
it, from any thread. A live camera's: none while it is not open or the system gave
no control handle. A recording's: the values recorded at the frame played last
(set: DEPZ_E_UNAVAILABLE). A program's source: those of its vtable's
camera_control\_\* (none without them; a write goes to its camera_control_set
as given, not truncated). Enum members: depz_source_control_enum_member.

### depz_source_controls_at

```c
DEPZ_API depz_status depz_source_controls_at(depz_source *s, size_t i, depz_control_t *out);
```

See [`depz_source_controls_count`](#depz_source_controls_count).

### depz_source_control_get

```c
DEPZ_API depz_status depz_source_control_get(depz_source *s, const char *name, depz_control_t *out);
```

See [`depz_source_controls_count`](#depz_source_controls_count).

### depz_source_control_enum_member

```c
DEPZ_API depz_status depz_source_control_enum_member(depz_source *s, const char *name, size_t i,
                                                     depz_enum_member_t *out);
```

Member i (from 0, below the row's enum_count) of an enum control of the source: the
same as depz_control_enum_member of DEPZ_SCOPE_CAMERA of a pipeline on it, for every
enum row of the source. The members of exposure_ms, exposure_min_ms and exposure_max_ms are the
exposures of the mode the source is open in, under the mains filter in force.
Errors: DEPZ_E_NOT_FOUND no such control, DEPZ_E_INVALID_ARGUMENT no such member.
Before the source is open (and after its close) no control is listed, but the
members of the camera family's own enum controls are answered; the rows of the
SDK's automatic exposure are not there yet: DEPZ_E_NOT_FOUND.

### depz_source_control_set_number

```c
DEPZ_API depz_status depz_source_control_set_number(depz_source *s, const char *name, double value);
```

Writes the device at once, the value as a whole number (truncated; an exposure limit
of the SDK's automatic, DEPZ_SCOPE_CAMERA above: as given); the frame
timer hears of a write the camera took. DEPZ_E_UNAVAILABLE: no control handle, or
the camera refused it. A storage control (pan_absolute, tilt_absolute,
focus_absolute, zoom_absolute: the stored calibration correction) is read-only
here and in DEPZ_SCOPE_CAMERA: DEPZ_E_INVALID_ARGUMENT, details {"name",
"reason": "storage_control"}.

### depz_source_set_initial_controls_json

```c
DEPZ_API depz_status depz_source_set_initial_controls_json(depz_source *s, const char *values_json);
```

A live camera's initial controls (Python: CameraSource(initial_controls=...)):
values_json a JSON object {name: value}, kept by the source and applied at every
depz_source_open right after its control handle opens: the automatic switches
(auto_exposure, white_balance_auto, focus_auto) first, for the automatic overwrites
an exposure or a gain sent before its switch, the rest in the order given. Each value as Python's float() reads it (a number, a bool, a
number's text), written as a whole number (an exposure limit: as given); one that cannot be read or written
(a storage control among them) is logged as a warning and skipped; one the
camera refuses is skipped. Without a control handle none is applied. NULL or "{}"
clears them. values_json not an object, or a source that is not a live camera:
DEPZ_E_INVALID_ARGUMENT; an open source: DEPZ_E_INVALID_STATE.

### depz_source_set_exposure_poll_ns

```c
DEPZ_API depz_status depz_source_set_exposure_poll_ns(depz_source *s, int64_t poll_ns);
```

How often a live camera's capture reads the timing controls back (auto_exposure,
exposure, power_line_frequency) to time each frame's exposure (Python:
CameraSource(exposure_poll_s=...), in ns: int(max(0, s) \* 1e9)): every poll_ns of
frame arrival; 0: only at the open. The default is 1 s (1000000000). Kept by the
source for its every open. poll_ns below 0, or a source that is not a live camera:
DEPZ_E_INVALID_ARGUMENT; an open source: DEPZ_E_INVALID_STATE.

## The view window of a wide-angle camera

A wide-angle calibration (fisheye, EUCM, splined; stereo or mono) is
rectified onto a view window: the part of the lens's field a canvas shows,
turned to an azimuth and an elevation, of a size between a 40 degree
diagonal and the lens's whole field (coverage 0 ... 1), in one of a few
projections (contracts/view/README.md, view.json). A pinhole calibration
shows a region of the rectified frame instead (depz_roi_t). The pipeline's
controls of scope DEPZ_SCOPE_VIEW set it: coverage, azimuth_deg,
elevation_deg, projection ("auto", "plane", "cylinder", "sphere",
"stereographic"); a change rebuilds the rectification maps only.

Directions are rays of the camera frame, which the window does not move: a
stereo pair's rectified frame (the left camera's centre, X along the
baseline towards the right camera, Y down, Z forward), a mono camera's own
frame. ray(theta, phi) = (sin theta, -sin phi cos theta, cos phi cos theta):
theta the azimuth (towards +X), phi the elevation (up). Canvas pixel
centres at whole numbers. Python: depz_camera_sdk.ViewGeometry.

### DEPZ_VIEW_*

```c
enum {
  DEPZ_VIEW_AUTO = 0,
  DEPZ_VIEW_PLANE = 1,
  DEPZ_VIEW_CYLINDER = 2,
  DEPZ_VIEW_SPHERE = 3,      /* stereo only */
  DEPZ_VIEW_STEREOGRAPHIC = 4  /* mono only */
};
```

The projections (depz_view_geometry_t.projection); DEPZ_VIEW_AUTO only in a
request (depz_canvas_options_t.view_projection; 0, so a zeroed request asks
for it).

### DEPZ_VIEW_DEPTH_*

```c
enum {
  DEPZ_VIEW_DEPTH_RANGE = 0,  /* the distance from the eye's centre along the pixel's ray */
  DEPZ_VIEW_DEPTH_Z = 1       /* the distance along the window's axis (a plane) */
};
```

What the depth of a view window is (depz_view_geometry_t.depth_kind).

### depz_view_geometry_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t projection;            /* DEPZ_VIEW_PLANE ... DEPZ_VIEW_STEREOGRAPHIC */
  double azimuth_deg;            /* the window centre's azimuth (a stereo one within +-89) */
  double elevation_deg;          /* the window centre's elevation, (-180, 180] */
  double coverage;               /* the size asked for, 0 ... 1 */
  int32_t width, height;         /* the canvas, pixels */
  double h_fov_deg, v_fov_deg;   /* the window's angles through its centre */
  double d_fov_deg;              /* sqrt(H^2 + V^2): the size the coverage is linear in */
  double px_per_deg;             /* canvas pixels per degree at the centre (both axes) */
  double lens_px_per_deg;        /* the left eye's raw pixels per degree there (NaN: not seen) */
  double valid_fraction;         /* the share of pixels every eye sees (the mask) */
  double edge_accuracy;          /* stereo: depth accuracy at the worst seen pixel as a share of
                                    straight ahead's; NaN for a mono camera */
  int32_t edge_warning;          /* 1: edge_accuracy below view.json edge_accuracy_warn */
  int32_t depth_kind;            /* DEPZ_VIEW_DEPTH_RANGE or DEPZ_VIEW_DEPTH_Z */
  int32_t is_stereo;             /* 1: a stereo pair's window (rows are epipolar planes) */
  double baseline_m;             /* NaN for a mono camera */
  int32_t right_shift_px;        /* the disparity offset the right eye's window moved by */
  /* the solved window: its centre's angles (radians), the angular pitch at
   * the centre (radians per pixel, both axes), its angles through the centre */
  double theta0, phi0, pitch, h_rad, v_rad;
  int32_t eye_w, eye_h;          /* the raw eye the outline is in */
  size_t outline_points;         /* how many points depz_view_outline gives */
  /* Appended (struct_size). A region of the window (depz_canvas_options_t's roi, a
   * pipeline's region of interest): the whole window's size (frame_width x frame_height,
   * the region's density) and the canvas's top-left pixel in it (x0, y0); the canvas
   * pixel (u, v) is the window's (u + x0, v + y0). Without a region: the canvas's size
   * and 0, 0. The window centre is canvas pixel ((frame_width - 1) / 2 - x0,
   * (frame_height - 1) / 2 - y0); the outline is the whole window's. */
  int32_t frame_width, frame_height;
  int32_t x0, y0;
  /* Appended (struct_size). Where the window's centre can be turned to, degrees: the
   * lens's common field at elevation 0 (azimuths; a stereo pair's within +-89) and at
   * azimuth 0 (elevations). What an Azimuth / Elevation slider spans. Python:
   * ViewGeometry.azimuth_range_deg, elevation_range_deg. */
  double azimuth_min_deg, azimuth_max_deg;
  double elevation_min_deg, elevation_max_deg;
  /* Appended (struct_size). The smallest off-axis angle (degrees, over the eyes) at which a lens
   * model of the calibration turns back (maps further directions to pixels nearer the centre: a
   * fit extrapolated past the corners its calibration saw); NaN when none does within 179.5
   * degrees. past_model_reach 1: the window shows directions past it in that eye (its picture
   * there is not mapped by the lens model; a viewer warns). Python: ViewGeometry.model_reach_deg
   * (None: NaN), past_model_reach. */
  double model_reach_deg;
  int32_t past_model_reach;
} depz_view_geometry_t;
```

### depz_frame_view

```c
DEPZ_API depz_status depz_frame_view(const depz_frame *f, depz_view_geometry_t *out);
```

The view window of a frame (the canvas it was rectified onto). A pinhole
calibration (no window), a frame not rectified:
DEPZ_E_UNAVAILABLE. Python: FramePacket.view (None).

### depz_frame_view_mask

```c
DEPZ_API depz_status depz_frame_view_mask(const depz_frame *f, uint8_t *buf, size_t cap, size_t *needed);
```

The pixels every eye sees: uint8 0/1, width x height, row by row. Buffer
rule: \*needed = width \* height elements; buf NULL (cap 0) asks for it; a
cap below it gives DEPZ_E_INVALID_ARGUMENT (and \*needed), nothing copied.
A frame without a view window: DEPZ_E_UNAVAILABLE. Python: ViewGeometry.mask.

### depz_frame_view_outline

```c
DEPZ_API depz_status depz_frame_view_outline(const depz_frame *f, float *buf, size_t cap, size_t *needed);
```

The window's border in the raw left eye: float32 x, y pairs (2 per point,
outline_points points), clockwise from the top left; NaN where the eye does
not see it. Buffer rule as depz_frame_view_mask, in floats (\*needed = 2 \*
outline_points). Python: ViewGeometry.outline_left_px.

### depz_calibration_view

```c
DEPZ_API depz_status depz_calibration_view(const depz_calibration *cal, depz_view_geometry_t *out);
```

The same of a calibration's canvas (depz_calibration_with_canvas). A
pinhole calibration: DEPZ_E_UNAVAILABLE; without a canvas:
DEPZ_E_INVALID_STATE.

### depz_calibration_view_mask

```c
DEPZ_API depz_status depz_calibration_view_mask(const depz_calibration *cal, uint8_t *buf, size_t cap,
                                                size_t *needed);
```

See [`depz_calibration_view`](#depz_calibration_view).

### depz_calibration_view_outline

```c
DEPZ_API depz_status depz_calibration_view_outline(const depz_calibration *cal, float *buf, size_t cap,
                                                   size_t *needed);
```

See [`depz_calibration_view`](#depz_calibration_view).

### depz_calibration_view_coverage

```c
DEPZ_API depz_status depz_calibration_view_coverage(const depz_calibration *cal, double h_fov_deg, int32_t width,
                                                    int32_t height, double azimuth_deg, double elevation_deg,
                                                    double *coverage);
```

The coverage (0 ... 1, depz_view_geometry_t.coverage) of the view window that is h_fov_deg
degrees across through its centre (> 0), at azimuth_deg / elevation_deg, on a canvas of
width x height: the largest window not wider, in the default projection. \*coverage is 1 when
even the lens's whole field is not wider. A pinhole calibration: DEPZ_E_UNAVAILABLE; a width
not a positive number, a direction not finite, a canvas of no pixels:
DEPZ_E_INVALID_ARGUMENT. Needs no canvas. Python: Calibration.view_coverage.

### depz_calibration_view_direction_of_raw

```c
DEPZ_API depz_status depz_calibration_view_direction_of_raw(const depz_calibration *cal, double x, double y,
                                                            depz_eye eye, double *azimuth_deg,
                                                            double *elevation_deg);
```

The view window's direction (\*azimuth_deg, \*elevation_deg: depz_canvas_options_t's view
angles) pointed at what the raw pixel (x, y) of `eye` sees (DEPZ_EYE_DEFAULT: the left): the
inverse of the lens model, for every wide-angle lens model; both NaN where it sees nothing.
Needs no canvas. x or y not finite, not an eye, the right eye of a mono calibration:
DEPZ_E_INVALID_ARGUMENT; a pinhole calibration: DEPZ_E_UNAVAILABLE. Python:
Calibration.view_direction_of_raw.

### depz_view_pixel_to_ray

```c
DEPZ_API depz_status depz_view_pixel_to_ray(const depz_view_geometry_t *g, double u, double v, double ray[3]);
```

The window's formulas on a geometry (no handle, nothing allocated).
The unit ray (x, y, z) of canvas pixel (u, v), camera frame. Python:
ViewGeometry.pixel_to_ray.

### depz_view_ray_to_pixel

```c
DEPZ_API depz_status depz_view_ray_to_pixel(const depz_view_geometry_t *g, const double ray[3], double *u, double *v,
                                            int32_t *reached);
```

The canvas pixel of a ray (any length); \*reached 0 (u, v NaN) where the
window's projection does not reach it (behind a plane, a stereo azimuth of
90 degrees or more, the stereographic antipode). It may lie outside the
canvas. Python: ViewGeometry.ray_to_pixel.

### depz_view_disparity_to_range

```c
DEPZ_API depz_status depz_view_disparity_to_range(const depz_view_geometry_t *g, double disparity, double u,
                                                  double v, double *range_m);
```

The range in metres from the left eye's centre along the ray of pixel
(u, v) of the true disparity d (canvas px); NaN where there is none. A
mono window: DEPZ_E_UNAVAILABLE. Python: ViewGeometry.disparity_to_range.

## Calibration: controls and the canvas

After the records they use (controls, eyes, images, regions: above).

### depz_calibration_control_count

```c
DEPZ_API depz_status depz_calibration_control_count(const depz_calibration *cal, size_t *n);
```

The calibration's controls with their values in it: canvas_fit_mode, and
rectify_alpha (OpenCV). A wide-angle calibration's view window is the
pipeline's (DEPZ_SCOPE_VIEW), not the calibration's. Python: controls(),
control_get, controls_to_dict. has_value and has_default as Python's None:
1 for a control with its value / default (a calibration's controls have
both: each is declared with a default and seeded with it), else 0.

### depz_calibration_control_at

```c
DEPZ_API depz_status depz_calibration_control_at(const depz_calibration *cal, size_t i, depz_control_t *out);
```

See [`depz_calibration_control_count`](#depz_calibration_control_count).

### depz_calibration_control_enum_member

```c
DEPZ_API depz_status depz_calibration_control_enum_member(const depz_calibration *cal, const char *name,
                                                          size_t i, depz_enum_member_t *out);
```

Member i of an enum control. A name it has not: DEPZ_E_NOT_FOUND.

### depz_calibration_with_control_number

```c
DEPZ_API depz_status depz_calibration_with_control_number(const depz_calibration *cal, const char *name,
                                                          double value, depz_calibration **out);
```

A new calibration with one control set, coerced as the reference's
control_set (clamped to [min, max], snapped to the step; rectify_alpha -1:
OpenCV's automatic alpha) and the rectification made again; no canvas. A
name it has not: DEPZ_E_NOT_FOUND (details {"control"}); a value an enum
does not have, or a text that is no number for a number:
DEPZ_E_INVALID_ARGUMENT. \_text for an enum of words (a number given as text
is read as a number). Python: control_set (the binding's Calibration takes
the new one).

### depz_calibration_with_control_text

```c
DEPZ_API depz_status depz_calibration_with_control_text(const depz_calibration *cal, const char *name,
                                                        const char *value, depz_calibration **out);
```

See [`depz_calibration_with_control_number`](#depz_calibration_with_control_number).

**The canvas: the rectified eyes as a model sees them**

(contracts/rectification/README.md)

### depz_canvas_options_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t canvas_width, canvas_height;  /* > 0 */
  int32_t eye_width, eye_height;  /* one eye as the camera delivers it (the calibration is
                                     rescaled to it); 0, 0: the calibration's image size */
  const depz_roi_t *roi;         /* a region of the rectified frame instead of all of it; NULL:
                                    the whole frame (a pinhole canvas only) */
  int32_t right_shift_px;        /* the right eye's window this far to the left (stereo) */
  depz_eye eye;                  /* the eye depth and points are in; default: left */
  /* Appended (struct_size): the view window of a wide-angle calibration
   * (base/view.h); ignored by a pinhole one. view_set 0 (or a struct_size that
   * ends before it) is the default window, whatever the fields below hold: the
   * whole field (coverage 1) straight ahead, projection auto. */
  int32_t view_set;              /* 1: the fields below are the window asked for */
  int32_t view_projection;       /* DEPZ_VIEW_AUTO (0) or a projection the camera takes */
  double view_coverage;          /* 0 ... 1 (clamped): 0 a 40 degree diagonal, 1 the whole field */
  double view_azimuth_deg, view_elevation_deg;
} depz_canvas_options_t;
```

### depz_canvas_options_init

```c
static inline void depz_canvas_options_init(depz_canvas_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
  o->roi = NULL;
  o->right_shift_px = 0;
  o->eye = DEPZ_EYE_DEFAULT;
  o->view_set = 0;
  o->view_projection = DEPZ_VIEW_AUTO;
  o->view_coverage = 1.0;
  o->view_azimuth_deg = 0.0;
  o->view_elevation_deg = 0.0;
}
```

### depz_calibration_with_canvas

```c
DEPZ_API depz_status depz_calibration_with_canvas(const depz_calibration *cal, const depz_canvas_options_t *opt,
                                                  depz_calibration **out);
```

A new calibration ready to rectify onto a canvas: its maps, layout and
canvas projection. A roi outside depz_roi_t's rule (Python InferenceRoi's
message: contracts/sdk/pipeline_config_vectors.json), a canvas not > 0, a region larger than the canvas, a
region on a view window, a view number not finite or a projection the
camera does not take (a sphere on a mono one, stereographic on a stereo
one), the right eye of a mono
calibration or with a shift, eye sizes of another aspect ratio:
DEPZ_E_INVALID_ARGUMENT. opt NULL: DEPZ_E_INVALID_ARGUMENT (the canvas size
is required). Python: the canvas of a pipeline (Calibration.\_prepare_canvas).

### depz_canvas_layout_t

```c
typedef struct {
  uint32_t struct_size;
  double scale;                  /* raw eye -> canvas pixel ratio */
  int32_t valid_w, valid_h;      /* the unpadded rectified region, canvas px */
  int32_t pad_x, pad_y;          /* its top-left corner in the canvas */
  int32_t eye_w, eye_h;          /* the raw eye */
  int32_t frame_x, frame_y, frame_w, frame_h;  /* a region's place in the whole frame; 0: none */
  int32_t right_shift_px;
  depz_eye eye;                  /* DEPZ_EYE_LEFT or DEPZ_EYE_RIGHT */
  int32_t canvas_width, canvas_height;
  int32_t is_view;               /* a wide-angle calibration's view window (base/view.h; else pinhole) */
  int32_t is_border_replicate;   /* remap's border repeats the edge (else black) */
} depz_canvas_layout_t;
```

Where the rectified eye sits in the canvas. Python: CanvasLayout.

### depz_calibration_canvas_layout

```c
DEPZ_API depz_status depz_calibration_canvas_layout(const depz_calibration *cal, depz_canvas_layout_t *out);
```

Without a canvas: DEPZ_E_INVALID_STATE.

### depz_calibration_canvas_projection

```c
DEPZ_API depz_status depz_calibration_canvas_projection(const depz_calibration *cal, depz_eye eye,
                                                        double out[12]);
```

The 3 x 4 projection (row major) of an eye on a pinhole canvas; DEPZ_EYE_DEFAULT:
the canvas's eye (the one depth and points are in). A view window has
none: DEPZ_E_UNAVAILABLE; without a canvas: DEPZ_E_INVALID_STATE;
the right eye of a mono calibration: DEPZ_E_INVALID_ARGUMENT.

### depz_eye_rectification_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t width, height;         /* the raw eye these hold for (the image size) */
  double K[9];
  double D[8];
  double R[9];
  double P[12];
} depz_eye_rectification_t;
```

An eye of a pinhole calibration (lens model opencv5 / opencv8) as OpenCV names
its calibration, row major, at the calibration's image size (no canvas
needed): K the raw eye's camera matrix, D its k1 k2 p1 p2 k3 k4 k5 k6, R the
rotation that rectifies it, P its rectified projection
(cv2.stereoRectify's R1 / P1, R2 / P2; mono: identity and K | 0). OpenCV's
initUndistortRectifyMap(K, D, R, P) rectifies the raw eye at its own size;
with the canvas's projection (depz_calibration_canvas_projection) in place of
P it gives the canvas, with the canvas's border (depz_canvas_layout_t's
is_border_replicate: BORDER_REPLICATE, else black) to match its pixels
exactly. DEPZ_EYE_DEFAULT: left. A wide-angle lens:
DEPZ_E_UNAVAILABLE, whichever eye is named (the lens is checked first); the
right eye of a mono calibration, an eye that is none of the three:
DEPZ_E_INVALID_ARGUMENT. Python: Calibration.eye_rectification.

### depz_calibration_eye_rectification

```c
DEPZ_API depz_status depz_calibration_eye_rectification(const depz_calibration *cal, depz_eye eye,
                                                        depz_eye_rectification_t *out);
```

See [`depz_eye_rectification_t`](#depz_eye_rectification_t).

### depz_calibration_canvas_map

```c
DEPZ_API depz_status depz_calibration_canvas_map(const depz_calibration *cal, depz_eye eye, int16_t *xy,
                                                 uint16_t *index, size_t pixels);
```

The canvas's remap of an eye (DEPZ_EYE_DEFAULT: left) in OpenCV's fixed point
(CV_16SC2 + CV_16UC1): canvas pixel k (row by row) reads the raw eye at
(xy[2k] + (index[k] & 31) / 32, xy[2k+1] + (index[k] >> 5) / 32);
(-1, -1, 0) where the lens model does not cover it. Into the caller's
buffers; pixels = canvas_width \* canvas_height (else DEPZ_E_INVALID_ARGUMENT).
Without a canvas: DEPZ_E_INVALID_STATE.

### depz_calibration_rectify

```c
DEPZ_API depz_status depz_calibration_rectify(const depz_calibration *cal, depz_eye eye, const depz_image_t *raw,
                                              void *out, int32_t out_stride_bytes);
```

A raw eye (BGR8, any size) rectified onto the canvas: OpenCV's remap,
bilinear, with the canvas's border; into the caller's canvas_width x
canvas_height BGR8 buffer (out_stride_bytes >= 3 \* canvas_width). Python:
the canvas remap of a calibration.

### depz_calibration_disparity_to_depth

```c
DEPZ_API depz_status depz_calibration_disparity_to_depth(const depz_calibration *cal, const float *disparity,
                                                         int32_t width, int32_t height, float *depth);
```

Disparity on the canvas (canvas px; float32, width x height, row by row)
to depth in metres: z = f \* B / d on a pinhole canvas; on a view window its
depth kind (base/view.h: z on a plane, else the range; the true disparity,
0 outside its mask); 0 where d <= 0.1 px. Float32 arithmetic as the
reference. Into the caller's buffer. A mono calibration: DEPZ_E_UNAVAILABLE;
a wide-angle calibration without a canvas: DEPZ_E_INVALID_STATE.
Python: Calibration.disparity_to_depth.

### depz_calibration_depth_to_point_cloud

```c
DEPZ_API depz_status depz_calibration_depth_to_point_cloud(const depz_calibration *cal, const float *depth,
                                                           int32_t width, int32_t height, float *points);
```

Depth (m) to points (x, y, z float32 per pixel, row by row) in the
rectified frame of the canvas eye. A map of the canvas's valid size is the
valid region (its pixel 0, 0 is canvas pixel pad_x, pad_y). A pinhole
canvas not made yet: DEPZ_E_INVALID_STATE. Python:
Calibration.depth_to_point_cloud.

## Recalibration

### depz_recal_state

```c
typedef int32_t depz_recal_state;
enum {
  DEPZ_RECAL_STATE_UNAVAILABLE = 0,
  DEPZ_RECAL_STATE_OFF = 1,
  DEPZ_RECAL_STATE_STARTING = 2,   /* no measurement yet */
  DEPZ_RECAL_STATE_NO_TEXTURE = 3, /* too few matched points */
  DEPZ_RECAL_STATE_ALIGNED = 4,
  DEPZ_RECAL_STATE_ADJUSTING = 5,  /* a correction is pending and will be applied */
  DEPZ_RECAL_STATE_DRIFT = 6,      /* a correction is pending and waits for a trigger */
  DEPZ_RECAL_STATE_MISALIGNED = 7, /* poor, nothing pending: see reason */
  DEPZ_RECAL_STATE_NOT_ENOUGH_DATA = 8 /* too few or weak matches to judge (shape_grade unknown): no evidence
                                          of a misalignment */
};
```

### depz_recal_grade

```c
typedef int32_t depz_recal_grade;
enum { DEPZ_GRADE_UNKNOWN = 0, DEPZ_GRADE_GOOD = 1, DEPZ_GRADE_FAIR = 2, DEPZ_GRADE_POOR = 3 };
```

### depz_recal_distance

```c
typedef int32_t depz_recal_distance;
enum {
  DEPZ_DISTANCE_UNVERIFIED = 0, /* nothing checks it: the factory's, a stored one, or the tracker's own */
  DEPZ_DISTANCE_VERIFIED = 1,   /* set from a known distance in this run */
  DEPZ_DISTANCE_SHIFTED = 2     /* the tracker sees it off by more than its bar, and it is not corrected */
};
```

What the depth scale rests on (Python: RecalibrationDistance). No grade: a
stereo pair shows its rows plainly and its depth scale hardly at all.

### depz_recal_status_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t available;           /* 0 for a mono camera or a lens model without support */
  char code[24];      /* status.json "unavailable" code; "" when available */
  depz_recal_mode mode;           /* the mode in force (never DEPZ_RECAL_AUTO) */
  depz_recal_profile profile;     /* the profile in force (never DEPZ_PROFILE_DEFAULT) */
  depz_recal_state state;
  /* The two things a calibration can be wrong in, told apart. The shape: how
   * well the rows of the two eyes meet - shape_grade, given for
   * row_misalignment_px (rms over the image, model pixels) with two of its
   * sigmas (row_uncertainty_px); NaN until measured. The distance: what the
   * depth scale rests on, and how far the tracker sees it off -
   * distance_shift_px, the disparity offset it sees and has not corrected
   * (signed: what offset_px would change by; model pixels at the image centre),
   * with its sigma; NaN while it sees none it can vouch for (which is no proof
   * of a right scale). distance_error_per_m: the same as what it does to the
   * distances - the share of its distance a point near the image centre is off
   * by, for every metre the depth gives it (positive: the depth reads too far;
   * 0.02 is 2 % at 1 m and 10 % at 5 m); NaN with distance_shift_px. */
  depz_recal_grade shape_grade;
  double row_misalignment_px;
  double row_uncertainty_px;
  depz_recal_distance distance;
  double distance_shift_px;
  double distance_uncertainty_px;
  double distance_error_per_m;
  int32_t points;
  double coverage;                /* 0..1 */
  double vertical_px, roll_deg, offset_px;  /* the correction in force, in model pixels / degrees */
  /* The correction in force, term by term (Python: Correction): the turns of
   * the right eye and its move up or down (as an angle of the baseline),
   * radians; all 0 on the base calibration. Extrinsics only. */
  double correction_pitch, correction_roll, correction_yaw, correction_ty;
  char reason[32];                /* status.json "reason" code; "" when unavailable */
  uint32_t unverified_terms;      /* DEPZ_TERM_* bits the matches could not vouch for */
  char storage[48];               /* status.json "storage" value, or "not stored: <code>" */
  int64_t measurements;
  int64_t corrections_applied;
  int32_t busy;                /* a triggered recalibration runs */
  double measure_ms;
  double interval_s;
  /* Appended (struct_size): why the last correction could not be put in force (a
   * log line: the failure's message, UTF-8, cut at a character to fit); "" when the
   * last one was. Python: RecalibrationStatus.error (None for ""). */
  char error[256];
} depz_recal_status_t;
```

Python: RecalibrationStatus. The code vocabularies (reason, storage,
unverified terms) are those of contracts/recalibration/status.json.

### depz_recal_status

```c
DEPZ_API depz_status depz_recal_status(depz_pipeline *p, depz_recal_status_t *out);
```

See [`depz_recal_status_t`](#depz_recal_status_t).

### depz_recal_unverified_reason

```c
DEPZ_API depz_status depz_recal_unverified_reason(depz_pipeline *p, uint32_t term, char *code,
                                                  size_t cap);
```

Why one unverified term could not be vouched for: a status.json
"unverified_terms" code ("camera_still", ...); "" when the term is checked.

### depz_recal_configure

```c
DEPZ_API depz_status depz_recal_configure(depz_pipeline *p, const depz_recal_config_t *c);
```

Changes the settings while the pipeline runs (as depz_pipeline_config_t's
recalibration at create).

### depz_recal_trigger

```c
DEPZ_API depz_status depz_recal_trigger(depz_pipeline *p, int32_t wait_ms, int32_t *applied);
```

Recalibrates now: measures a short burst and applies a significant
correction, whatever the mode. wait_ms 0: returns at once (watch the
status); else waits up to wait_ms (DEPZ_E_TIMEOUT). \*applied (may be NULL):
1 when a correction was applied.

### depz_recal_reset

```c
DEPZ_API depz_status depz_recal_reset(depz_pipeline *p, int32_t wait_ms);
```

Reset correction: back to the camera's base calibration, in force at once,
and stored as "no correction" in the camera (and its web copy when that is
on) in every mode, whatever persist says: the old correction does not come
back at the next start. The mode stays (continuous starts over from the base
calibration). A recording: DEPZ_E_UNAVAILABLE, details {"source":
"recording"}. Waits for it up to wait_ms (DEPZ_E_TIMEOUT); 0: 10 s. Python:
Recalibration.reset_correction().

### depz_recal_set_reference_distance

```c
DEPZ_API depz_status depz_recal_set_reference_distance(depz_pipeline *p, double true_m,
                                                       double measured_m, int32_t wait_ms);
```

Sets the depth scale from one known distance: a point the pipeline gives
at measured_m metres is true_m metres away. Waits for it up to wait_ms
(DEPZ_E_TIMEOUT); 0: 10 s.

### depz_recal_event_kind

```c
typedef int32_t depz_recal_event_kind;
enum {
  DEPZ_RECAL_EVENT_AUTO = 1,      /* continuous mode */
  DEPZ_RECAL_EVENT_MANUAL = 2,    /* a trigger */
  DEPZ_RECAL_EVENT_RESTORE = 3,   /* the stored correction, applied at start */
  DEPZ_RECAL_EVENT_REFERENCE = 4, /* a known distance */
  DEPZ_RECAL_EVENT_RESET = 5,
  DEPZ_RECAL_EVENT_ROLLBACK = 6   /* a correction that did not hold up, taken back */
};
```

### depz_recal_event_t

```c
typedef struct {
  uint32_t struct_size;
  double time;                  /* wall clock, seconds since the epoch */
  depz_recal_event_kind kind;
  double before_px, after_px;     /* NaN when not measured */
  double vertical_px, roll_deg, offset_px;
  double correction_pitch, correction_roll, correction_yaw, correction_ty;  /* in force after it */
} depz_recal_event_t;
```

One change recalibration made. Python: RecalibrationEvent.

### depz_recal_history

```c
typedef struct depz_recal_history depz_recal_history;
```

This run's changes at or after since_s (wall clock): a snapshot.

### depz_recal_history_get

```c
DEPZ_API depz_status depz_recal_history_get(depz_pipeline *p, double since_s,
                                            depz_recal_history **out);
```

See [`depz_recal_history`](#depz_recal_history).

### depz_recal_history_count

```c
DEPZ_API depz_status depz_recal_history_count(const depz_recal_history *h, size_t *n);
```

See [`depz_recal_history`](#depz_recal_history).

### depz_recal_history_at

```c
DEPZ_API depz_status depz_recal_history_at(const depz_recal_history *h, size_t i,
                                           depz_recal_event_t *out);
```

See [`depz_recal_history`](#depz_recal_history).

### depz_recal_history_release

```c
DEPZ_API void depz_recal_history_release(depz_recal_history *h);
```

See [`depz_recal_history`](#depz_recal_history).

### depz_recal_sample_t

```c
typedef struct {
  uint32_t struct_size;
  double time;                  /* wall clock, seconds since the epoch */
  double row_misalignment_px;   /* as depz_recal_status_t's at that time, */
  double row_uncertainty_px;    /* its one-sigma uncertainty */
  depz_recal_grade shape_grade; /* and the grade given for it */
  double distance_shift_px;     /* as depz_recal_status_t's at that time; NaN: no disparity offset seen */
  int32_t points;               /* matched points the estimate rested on */
  double coverage;              /* share of the image (0..1) that held matched points */
} depz_recal_sample_t;
```

One measurement of the alignment (only those with an estimate: the grade
is never DEPZ_GRADE_UNKNOWN). Python: RecalibrationSample.

### depz_recal_samples

```c
typedef struct depz_recal_samples depz_recal_samples;
```

This run's measurements at or after since_s (wall clock), oldest first (the
last 1200): a snapshot. Python: Recalibration.samples(since).

### depz_recal_samples_get

```c
DEPZ_API depz_status depz_recal_samples_get(depz_pipeline *p, double since_s,
                                            depz_recal_samples **out);
```

See [`depz_recal_samples`](#depz_recal_samples).

### depz_recal_samples_count

```c
DEPZ_API depz_status depz_recal_samples_count(const depz_recal_samples *s, size_t *n);
```

See [`depz_recal_samples`](#depz_recal_samples).

### depz_recal_samples_at

```c
DEPZ_API depz_status depz_recal_samples_at(const depz_recal_samples *s, size_t i,
                                           depz_recal_sample_t *out);
```

See [`depz_recal_samples`](#depz_recal_samples).

### depz_recal_samples_release

```c
DEPZ_API void depz_recal_samples_release(depz_recal_samples *s);
```

See [`depz_recal_samples`](#depz_recal_samples).

## Extensions

A program extends the SDK with its own frame source and its own pipeline
stage here, its own engine and model in inference.h (c_api.md section 12).
Each is a vtable: a struct of callbacks with struct_size first, the
program's user pointer and a release callback. The library copies the
vtable (the fields struct_size covers; a field beyond it is NULL) and calls
release(user) once, when the last reference to the object goes (a create
that fails does not call it: user stays the program's). A callback
returns DEPZ_OK or a status; depz_error_set gives that failure its message
and details. Callbacks of a running pipeline come from the pipeline's
thread (section 5): one at a time per object, never two at once.

### depz_error_set

```c
DEPZ_API void depz_error_set(depz_status code, const char *message, const char *details_json);
```

For an extension's callback: the failure it is about to return, with a
short English message and its details (a JSON object; NULL: none). The call
that ran the callback fails with this code, and depz_last_error gives the
message and details. Python: raise DepzError(code, message, details) - as
there, no message (NULL or "") is the code's meaning of errors.json; details
that are not a JSON object are kept as their text under "details".
DEPZ_OK clears the thread's last error.

### depz_frame_put_image

```c
DEPZ_API depz_status depz_frame_put_image(depz_frame *f, depz_image_kind kind, const depz_image_t *img);
```

Puts an image into a frame that is still being made: inside a stage's
process (or submit, or complete) callback, for the frame it got. A frame already handed out is
refused (DEPZ_E_INVALID_STATE): the library never changes a frame a program
holds. The pixels are copied; img->data stays the caller's. An image of this
kind already in the frame is replaced; the pixels depz_frame_image gave for
the one replaced stay valid while the frame lives.

**An own frame source. Python: FrameSource (open, grab, close).**

### depz_source_vtable_t

```c
typedef struct {
  uint32_t struct_size;
  void *user;
  /* Opens the source and describes it: *info has its struct_size set and is
   * otherwise zero. Required. */
  depz_status (*open)(void *user, depz_source_info_t *info);
  /* One frame: the picture (BGR8; both eyes side by side for a stereo source)
   * and its time (pts_us, source-local). image->data stays the source's: the
   * library copies it before the next call. Waits up to timeout_ms (-1: no
   * limit); nothing within the time: DEPZ_E_TIMEOUT; the end of a finite
   * source: DEPZ_E_END_OF_STREAM. Required. */
  depz_status (*grab)(void *user, int32_t timeout_ms, depz_image_t *image, int64_t *pts_us);
  /* Closes it; it may be opened again. NULL: nothing to do. */
  depz_status (*close)(void *user);
  /* The last reference went: free user. NULL: nothing to free. */
  void (*release)(void *user);
  /* Appended (struct_size): a source that gives a camera's own bytes as well
   * as the pictures (Python: a FrameSource's RawFrame.payload), so that a
   * pipeline on it can record it; their format is the info's fourcc. The bytes
   * of the frame the last grab gave, as the camera sent them: called only while
   * a recording runs on the source, on the grab's thread, right after a grab
   * that gave DEPZ_OK. *data / *size stay valid until the next grab or close;
   * the library copies them before either. A recording stores them verbatim,
   * a replay decodes them by the fourcc. A non-OK status, or data NULL / size
   * 0: that frame is not recorded; the recording stops with that status (its
   * result's error) and depz_pipeline_last_error tells it; the picture goes
   * on. NULL: the source gives pictures only, and depz_recording_start refuses
   * (DEPZ_E_UNAVAILABLE); so it does for a fourcc "" or other than MJPG / YUYV
   * (details {"fourcc": ...}). */
  depz_status (*payload)(void *user, const void **data, size_t *size);
  /* The anchors of pts_us = 0: called once per recording, after its first
   * frame's grab, on the grab's thread. The recording needs the monotonic one
   * (the file's T0_HOST_NS tag): NULL here, depz_recording_start refuses
   * (DEPZ_E_UNAVAILABLE, details {"missing": "t0"}); has_t0_monotonic 0 at the
   * first frame, the recording fails (DEPZ_E_UNAVAILABLE, details
   * {"missing": "t0_monotonic_ns"}; its result's error and
   * depz_pipeline_last_error); a non-OK status, the recording fails with that
   * status. Without the UTC one, T0_UTC_NS is the wall clock when the library
   * writes the first frame (later than its capture by the queues). */
  depz_status (*t0)(void *user, depz_source_anchors_t *out);
  /* The source's calibration in force (Python: FrameSource.active_calibration):
   * called when a pipeline is made on the source (depz_pipeline_create, the
   * caller's thread, the source maybe not open yet: the reference's Pipeline
   * reads active_calibration at its making, pipeline.py:303; not while
   * another pipeline runs on it), after every open that succeeded (reopens
   * included, the opening thread) and after every grab that gave a frame
   * (the pipeline's worker), as the reference's pipeline reads it per frame
   * (pipeline.py _sync_calibration_to_source).
   * Never at the same time as the source's grab or close (the same thread,
   * after the grab returned): a source needs no lock for it. A failure at
   * the pipeline's making fails depz_pipeline_create with that status.
   * DEPZ_OK with *out set: another calibration, in force from this frame on:
   * a new calibration the source made for this call (depz_calibration_from_json,
   * ...); the library owns it from then on and releases it; the source neither
   * uses nor releases it after the call. Give one only when it changed: each
   * one given is adopted anew (the geometry rebuilt). DEPZ_OK with *out NULL
   * or DEPZ_E_NOT_FOUND: unchanged (none until a first one came). Another
   * status: *out is ignored (the source must not set it) and the call that
   * ran it fails with that status: an open closes the source again (close);
   * at a grab that frame fails, the next grabs go on.
   * The first one given, at an open or at a grab, is the source's base
   * calibration, as a camera's or a recording's (depz_source_base_calibration);
   * the latest is its active one (depz_source_active_calibration); before the
   * first both give DEPZ_E_UNAVAILABLE. The pipeline takes it as the reference
   * takes a replay's: depz_pipeline_calibration gives it, frames are
   * rectified with it, recalibration (available for a stereo one; its default
   * mode by the info's is_live) and depz_pipeline_apply_correction work
   * against it; the pipeline's replay_calibration_mode "none" keeps the
   * first; there is no correction store (nothing stored, no web copy).
   * - A mono calibration makes the source mono at its open, whatever the
   *   info's is_stereo (Python: FrameSource.is_mono, sources/base.py:201-213:
   *   a mono active calibration is a mono source).
   * - The eye layout is the open's while the source is open (the reference's
   *   pipeline takes is_mono once, at its making: pipeline.py:476): a
   *   calibration given at a grab whose is_stereo is not the open source's
   *   (a first one included) fails the grab with DEPZ_E_CALIBRATION_MALFORMED,
   *   details {"calibration": "is_stereo", "was": ..., "now": ...}, and is not
   *   adopted; a pipeline's worker stops on it (depz_pipeline_get gives it).
   * - A calibration of another eye size than the frames is scaled to them
   *   (the reference's _rebuild_calibration_geometry, pipeline.py: "built for
   *   a different SBS resolution ... adapt"), never refused.
   * - A reopen that gives none keeps the one in force (the reference adopts a
   *   source's calibration only when there is one: "target_cal is None:
   *   return").
   * NULL: no calibration. */
  depz_status (*calibration)(void *user, depz_calibration **out);
  /* Appended (struct_size): the source's camera controls, its DEPZ_SCOPE_CAMERA
   * and depz_source_control_* (Python: a FrameSource's list_camera_controls and
   * its camera_controls handle's get / set). From any thread the program calls
   * those functions on; the library does not serialize them with grab.
   * - camera_controls_count / camera_control_at: the controls listed, each
   *   with its current value (has_value 0: unknown); both or neither. NULL:
   *   none listed. The count has no status: one that fails sets its error with
   *   depz_error_set, and the listing fails with it (an error it dealt with itself, left by a
   *   call of the SDK: depz_error_set(DEPZ_OK, NULL, NULL)). A control's enum members (enum_count of them):
   *   camera_control_enum_member; NULL: an enum lists none.
   * - camera_control_set: the control handle (Python: camera_controls not
   *   None). The value as given (no rounding, no clamping): *taken 1 when the
   *   camera took it, 0 when it refused (DEPZ_E_UNAVAILABLE "the camera
   *   refused ..."); a status other than DEPZ_OK fails the write with it. A
   *   storage control (pan_absolute, tilt_absolute, focus_absolute,
   *   zoom_absolute) is refused before it is called, as for a camera. NULL: no
   *   handle; a write is DEPZ_E_UNAVAILABLE ("a program's frames").
   * - camera_control_get: the handle's read of one control (*has_value 0:
   *   none), with the handle only; NULL: the value the list gives. */
  size_t (*camera_controls_count)(void *user);
  depz_status (*camera_control_at)(void *user, size_t i, depz_control_t *out);
  depz_status (*camera_control_enum_member)(void *user, const char *name, size_t i, depz_enum_member_t *out);
  depz_status (*camera_control_get)(void *user, const char *name, int32_t *has_value, double *value);
  depz_status (*camera_control_set)(void *user, const char *name, double value, int32_t *taken);
} depz_source_vtable_t;
```

### depz_source_create_custom

```c
DEPZ_API depz_status depz_source_create_custom(depz_context *ctx, const depz_source_vtable_t *vt,
                                               depz_source **out);
```

A source made of the program's callbacks. It is used like any source:
depz_source_open / grab / close, or under a pipeline.

### depz_decode_options_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t eye_rotations_deg[2];  /* the left and the right eye's turn: 0, 90, -90 (+ =
                                    counter-clockwise), both 0 or both turned; default 0, 0 */
  int32_t eyes_swapped;          /* 1: the left eye is the frame's right half; default 0 */
  int32_t is_stereo;             /* both eyes side by side, each turned; default 0: one picture
                                    (the left half's sensor: turned by the turn of the eye it holds) */
} depz_decode_options_t;
```

How depz_decode_bgr puts the eyes upright. Python: FrameSource.eye_rotations_deg,
eyes_swapped, is_mono (rotate_eyes).

### depz_decode_options_init

```c
static inline void depz_decode_options_init(depz_decode_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
}
```

See [`depz_decode_options_t`](#depz_decode_options_t).

### depz_decode_bgr

```c
DEPZ_API depz_status depz_decode_bgr(const void *data, size_t size, const char *fourcc, int32_t width,
                                     int32_t height, const depz_decode_options_t *opt, depz_frame **out);
```

A camera's bytes decoded as the SDK decodes a grabbed frame, for a program's
own source: YUYV and NV12 (in any case, width x height their size), else MJPEG (it
reads its own size; as the reference, every other fourcc is read as MJPEG), each
eye then turned (opt; NULL: the defaults). \*out: a new frame with the picture as
its DEPZ_IMAGE_RAW (BGR8), nothing else; the caller releases it
(depz_frame_release, c_api.md section 4). Bytes that do not decode (a corrupt
JPEG, empty bytes, a short YUYV or NV12 payload; an ordinary dropped frame, Python's
None): DEPZ_E_UNAVAILABLE. A rotation not 0, 90 or -90, or one eye turned and the
other not: DEPZ_E_INVALID_ARGUMENT
(the reference's message); fourcc or out NULL: DEPZ_E_INVALID_ARGUMENT. Python:
FrameSource.decode_to_bgr's default.

**An own pipeline stage. Python: Stage (name, streams, prepare(geometry), process(frame), controls(), info()).**

### depz_stage_geometry_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t canvas_width, canvas_height;  /* the eye images a stage gets, px */
  double fx, fy, cx, cy;                /* the canvas intrinsics, px; NaN when not known */
  double baseline_m;                    /* NaN for one eye or when not known */
  int32_t eye_rotations_deg[2];         /* the left and the right eye's turn (a Varius V); 0, 0 */
  int32_t eyes_swapped;                 /* 1: the eyes came in swapped halves (Ultra Short Varius V) */
  int32_t is_stereo;
  int32_t is_rectified;                 /* 0: the eyes as captured */
  /* Appended (struct_size). The eye the intrinsics, depth and point cloud are
   * in: left, or right when a stage asked for that eye alone. */
  depz_eye eye;
  /* Where the rectified eye sits in the canvas: depz_canvas_layout_t's fields
   * (as depz_calibration_canvas_layout gives them), when the pipeline rectifies
   * (has_layout; is_rectified is then 1 too: a source with a calibration;
   * without one both stay 0). */
  int32_t has_layout;
  double layout_scale;
  int32_t layout_valid_w, layout_valid_h;
  int32_t layout_pad_x, layout_pad_y;
  int32_t layout_eye_w, layout_eye_h;
  int32_t layout_frame_x, layout_frame_y, layout_frame_w, layout_frame_h;
  int32_t layout_right_shift_px;
  depz_eye layout_eye;
  int32_t layout_canvas_width, layout_canvas_height;
  int32_t layout_is_view;
  int32_t layout_is_border_replicate;
  /* Appended (struct_size). On a view window without a projection matrix (fx
   * NaN: a cylinder, sphere or stereographic window), its pixels per radian at
   * the centre (1 / pitch, both axes): the focal length of a pinhole with the
   * same angular resolution there; NaN otherwise. A plane window has fx, fy,
   * cx, cy in its own frame. Python: StageGeometry.px_per_rad_x / _y. */
  double px_per_rad_x, px_per_rad_y;
} depz_stage_geometry_t;
```

What the pipeline tells its stages before the first frame and after each
change. Python: StageGeometry.

### DEPZ_CANVAS_EYE_*

```c
enum { DEPZ_CANVAS_EYE_LEFT = 1, DEPZ_CANVAS_EYE_RIGHT = 2 };
```

What a stage asks the pipeline to rectify onto. Python: CanvasRequest. The
requests of a pipeline's stages must agree on size, region and shift (start
fails with DEPZ_E_INVALID_ARGUMENT otherwise); the eyes are their union.

### depz_canvas_request_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t width, height;         /* the canvas, px (a model's input) */
  uint32_t eyes;                 /* DEPZ_CANVAS_EYE_* bits; 0: DEPZ_E_INVALID_ARGUMENT */
  int32_t has_region;            /* 0: the whole rectified frame */
  double region_x, region_y, region_w, region_h;  /* depz_roi_t's fields, when has_region */
  int32_t region_frame_width;
  int32_t right_shift_px;        /* both eyes only: the right eye's window this many px to the left */
} depz_canvas_request_t;
```

See [`DEPZ_CANVAS_EYE_*`](#depz_canvas_eye_).

### depz_stage_vtable_t

```c
typedef struct {
  uint32_t struct_size;
  const char *name;              /* unique within a pipeline: "depth", "my_filter"; copied */
  uint32_t streams;              /* DEPZ_STREAM_* bits this stage adds: it runs on
                                    a frame only while one of them is on (pull);
                                    0: it is never called */
  void *user;
  /* Before the first frame and after each change of geometry. NULL: nothing. */
  depz_status (*prepare)(void *user, const depz_stage_geometry_t *g);
  /* Every frame, in the order of the pipeline's stages: reads the frame
   * (depz_frame_image) and adds to it (depz_frame_put_image). Required.
   * A failure drops this frame only (no later stage runs on it; the
   * pipeline goes on): depz_pipeline_last_error tells it until a later frame
   * gets through every stage. DEPZ_E_ABORTED (the stop path) drops it
   * quietly. Python: an exception in Stage.process / StagePending.finish.
   * last_error's message is "DepzError: <message>"; a binding's stage that
   * fails with its language's exception names it in the details' string
   * "exception_type" (the message then "<exception_type>: <message>"; the key
   * is not kept in last_error's details). */
  depz_status (*process)(void *user, depz_frame *f);
  /* Its controls (scope DEPZ_SCOPE_STAGE with its name). NULL: none. The count fails
   * as a source's camera_controls_count does. */
  size_t (*control_count)(void *user);
  depz_status (*control_at)(void *user, size_t i, depz_control_t *out);
  depz_status (*control_set_number)(void *user, const char *name, double value);
  depz_status (*control_set_text)(void *user, const char *name, const char *value);
  /* What it is, a JSON object (buffer rule of depz_last_error_details).
   * NULL: {"name": ...}. */
  depz_status (*info)(void *user, char *buf, size_t cap, size_t *needed);
  /* The last reference went: free user. NULL: nothing to free. */
  void (*release)(void *user);
  /* Appended (struct_size): the frames lost their continuity (a replay's
   * seek): forget per-frame state (a temporal filter's). From the pipeline's
   * worker, between two frames. NULL: nothing to forget. Python: Stage._reset. */
  void (*reset)(void *user);
  /* Appended (struct_size). The canvas it needs (Python: requested_canvas):
   * fills *req (struct_size set, the rest zero on entry) and sets *wanted to 1;
   * *wanted left 0: no wish. A flag, not a status, so that a failure is a
   * failure: a status other than DEPZ_OK (with depz_error_set's message) fails
   * start. Called on start's thread before prepare and after each change of the
   * stage's controls (another canvas then: built again, prepare called again; one
   * that is refused: the control's value put back), never per frame. NULL: no
   * wish. */
  depz_status (*requested_canvas)(void *user, depz_canvas_request_t *req, int32_t *wanted);
  /* Python: Stage.warmup. Once, in start, on a thread of the pipeline's while
   * the source opens on start's thread (both callbacks may run at the same
   * time); start waits for it and fails with its status. NULL: nothing. */
  depz_status (*warmup)(void *user);
  /* Appended (struct_size). The frames it computes at once (Python: info()'s
   * "parallel_runs"; the stage's depz_stage_info / the pipeline's info report
   * what its info callback says); 0: 1; < 0: depz_stage_create
   * DEPZ_E_INVALID_ARGUMENT, details {"parallel_runs": n}. A pipeline without
   * pipeline_depth keeps one more frame in flight than its stages' largest (no
   * ceiling but pipeline_depth's own), as the reference. Read at start, never
   * per frame. Counted with or without the asynchronous four below; without
   * them no frame overlaps in this stage, whatever it says. */
  int32_t parallel_runs;
  /* Appended (struct_size). An asynchronous stage (Python: Stage.process
   * returning a StagePending): the pipeline keeps frames in flight
   * (pipeline_depth). All four, or none (a partial set: depz_stage_create
   * DEPZ_E_INVALID_ARGUMENT, details {"vtable": "submit,wait,complete,cancel",
   * "missing": [...]}). With them the pipeline calls submit instead of process
   * (process stays required). C and the Python binding; the C++ wrapper's
   * depz::Stage has no asynchronous form yet.
   *
   * The lifecycle is the one of depz_model_vtable_t's runs: every run submit
   * started ends with exactly one complete or exactly one cancel, never both,
   * never neither; a failing submit starts no run. Unlike the model's, every
   * call here is on the pipeline's worker, one at a time: no call overlaps
   * another (no run thread).
   *
   * submit (Python: Stage.process): as process, on the frame's canvases (read
   * inside submit only: they are the next frame's afterwards). *run NULL with
   * DEPZ_OK: the frame is done now (its streams written; Python's None) - so,
   * unlike a model's run, a stage's run is never NULL. Else *run is the frame's
   * work in flight, the program's, opaque. A failure drops the frame, as a
   * failing process.
   *
   * wait (Python: StagePending.done when timeout_ms is 0, else
   * StagePending.wait): DEPZ_OK: done; DEPZ_E_TIMEOUT: not yet; any other
   * status: the work failed - the frame is dropped with it (as a failing
   * process), complete is not called, cancel ends the run. Only the oldest
   * frame in flight is waited for; timeout_ms is bounded (a stop is seen between two
   * waits; once the worker has seen it, the runs left are cancelled, not waited for).
   *
   * complete (Python: StagePending.finish): once, after wait gave DEPZ_OK, in
   * frame order; ends the run whatever it returns. f is the frame submit got
   * (valid from submit until the run's complete or cancel returns): it reads
   * the earlier stages' streams and writes its own (depz_frame_image /
   * depz_frame_put_image), not the canvases. A failure drops that frame only
   * (the rules of process).
   *
   * cancel: ends a run whose frame was dropped (a seek, a rebuild, stop: oldest
   * first) or whose wait failed; no complete follows. Every run has ended
   * before the stage's release. */
  depz_status (*submit)(void *user, depz_frame *f, void **run);
  depz_status (*wait)(void *user, void *run, int32_t timeout_ms);
  depz_status (*complete)(void *user, void *run, depz_frame *f);
  void (*cancel)(void *user, void *run);
  /* Member i of its enum control name (enum_count of them; depz_control_enum_member).
   * NULL: its controls have no enum, or DEPZ_E_UNAVAILABLE. */
  depz_status (*control_enum_member)(void *user, const char *name, size_t i, depz_enum_member_t *out);
} depz_stage_vtable_t;
```

### depz_stage_create

```c
DEPZ_API depz_status depz_stage_create(const depz_stage_vtable_t *vt, depz_stage **out);
```

### depz_stage_release

```c
DEPZ_API void depz_stage_release(depz_stage *st);
```

### depz_stage_info

```c
DEPZ_API depz_status depz_stage_info(const depz_stage *st, char *buf, size_t cap, size_t *needed);
```

The stage's info() JSON. Buffer rule as depz_last_error_details.

## Settings (`depz/inference.h`)

DEPZ Camera SDK - C API, the inference module (libdepz_inference).

Models, engines and inference: the catalog (contracts/models.json), what
this host runs (contracts/models/engines.json), the cache and the download,
a model loaded on an engine; and the program's own engines and models.
Contract rules: contracts/sdk/c_api.md; the base types: depz/depz.h.

### depz_inference_config_t

```c
typedef struct {
  uint32_t struct_size;
  uint32_t api_version;          /* = DEPZ_API_VERSION the caller was built with */
  int32_t tensorrt_opt_level;    /* 0..5; default 1 (DEPZ_TENSORRT_OPT_LEVEL) */
  /* Appended (struct_size). */
  const char *model_index;       /* a mirror of the model files: a base URL (https://, file://) serving
                                    each at <base>/<registry slug>, asked instead of the depz.ai
                                    resolver; NULL: the resolver (DEPZ_MODEL_INDEX). Copied by
                                    depz_inference_configure; from_env's points into the environment
                                    or this thread's storage until its next call */
} depz_inference_config_t;
```

Everything the inference library would otherwise take from the environment
(contracts/settings.json "inference_settings", the fields with "c": true).
Python: InferenceSettings. The library reads no DEPZ\_\* variable by itself:
depz_inference_config_from_env does, when asked.

### depz_inference_config_init

```c
static inline void depz_inference_config_init(depz_inference_config_t *cfg) {
  memset(cfg, 0, sizeof *cfg);
  cfg->struct_size = (uint32_t)sizeof *cfg;
  cfg->api_version = DEPZ_API_VERSION;
  cfg->tensorrt_opt_level = 1;
}
```

Sets struct_size, api_version and every default (inline, as every \*\_init).

### depz_inference_config_from_env

```c
DEPZ_INFERENCE_API depz_status depz_inference_config_from_env(depz_inference_config_t *inout);
```

Overwrites the fields of \*inout whose DEPZ\_\* variable is set (contracts/
settings.json "inference_settings", vectors "inference_from_env").

### depz_inference_configure

```c
DEPZ_INFERENCE_API depz_status depz_inference_configure(depz_context *ctx,
                                                        const depz_inference_config_t *cfg);
```

Puts the inference settings of a context (the context copies cfg; NULL: the
defaults). Models created from then on use them. Python: configure_inference.

## Models and engines (`depz/inference.h`)

### depz_default_for

```c
typedef int32_t depz_default_for;
enum {
  DEPZ_DEFAULT_FOR_NONE = 0,     /* not a recommended model */
  DEPZ_DEFAULT_FOR_STEREO = 1,   /* for a source with two eyes */
  DEPZ_DEFAULT_FOR_MONO = 2      /* for a source with one eye */
};
```

What a model is the catalog's recommended model for (contracts/models/catalog.json
default_for). Python: ModelInfo.default_for, None / "stereo" / "mono".

### depz_depth_output

```c
typedef int32_t depz_depth_output;
enum {
  DEPZ_DEPTH_OUTPUT_METRIC = 0,            /* metres (a stereo model; Metric3D) */
  DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE = 1   /* an affine function of the inverse depth (Depth Anything) */
};
```

What a model's depth is (contracts/models.json depth_output). Python: ModelInfo.depth_output,
"metric" / "relative_inverse".

### depz_model_info_t

```c
typedef struct {
  uint32_t struct_size;
  char slug[48];                 /* "lite-any-stereo" */
  char label[64];                /* short display name (data) */
  int32_t neural;
  int32_t mono;               /* a monocular depth model */
  int32_t outputs_depth;         /* gives depth itself, not disparity */
  int32_t variant_count;
  /* Appended (struct_size): the catalog's depth facts (contracts/models.json). */
  double max_disparity_px;       /* the largest disparity it outputs, input pixels; 0: no fixed
                                    ceiling or not known */
  int32_t disparity_offset_verified;  /* a disparity offset was measured to work with it */
  int32_t consistency_check;     /* it has the left-right consistency check (a control) */
  /* Appended (struct_size): the catalog's licence and recommendation (contracts/models.json;
   * "" is Python's None). */
  char licence[64];              /* the licence of the weights: "MIT", "non-commercial" */
  char licence_url[256];         /* where the licence is written */
  depz_default_for default_for;  /* the recommended model for a source with two eyes / one eye
                                    (contracts/models/catalog.json); DEPZ_DEFAULT_FOR_NONE */
  char default_variant[48];      /* with default_for: the recommended variant */
  /* Appended (struct_size): what its depth is (DEPZ_DEPTH_OUTPUT_*); a stereo model's is
   * metric (metres from the calibration). Python: ModelInfo.depth_output. */
  depz_depth_output depth_output;
} depz_model_info_t;
```

One model family of the catalog (contracts/models.json).

### depz_model_count

```c
DEPZ_INFERENCE_API depz_status depz_model_count(depz_context *ctx, size_t *n);
```

See [`depz_model_info_t`](#depz_model_info_t).

### depz_model_at

```c
DEPZ_INFERENCE_API depz_status depz_model_at(depz_context *ctx, size_t i, depz_model_info_t *out);
```

See [`depz_model_info_t`](#depz_model_info_t).

### depz_model_variant_t

```c
typedef struct {
  uint32_t struct_size;
  char slug[48];                 /* "v2-s-640x384" */
  char label[64];
  int32_t input_width, input_height;  /* 0, 0: any size (a classical matcher) */
  /* Appended (struct_size): */
  double disparity_error_px;     /* typical disparity error at this size, input pixels; 0 means
                                    none: not measured */
} depz_model_variant_t;
```

### depz_model_variant_at

```c
DEPZ_INFERENCE_API depz_status depz_model_variant_at(depz_context *ctx, const char *model_slug, size_t i,
                                                     depz_model_variant_t *out);
```

### depz_engine_class_t

```c
typedef int32_t depz_engine_class_t;
```

An engine's coarse hardware class (contracts/models/engines.json "engine_classes"):
frozen ids, never renumbered or reused, a class only ever appended; 0 is unknown.
The order of the classes is their "rank" there, not these values. Python:
EngineInfo.engine_class (the name; a program ranks the classes by the contract's "rank").
GENERATED by scripts/export_contracts.py from engines.json (the block between
the markers).

### depz_engine_class_code

```c
enum depz_engine_class_code {
  DEPZ_ENGINE_CLASS_UNKNOWN = 0,
  /* BEGIN engines.json engine_classes */
  DEPZ_ENGINE_CLASS_CPU = 1,
  DEPZ_ENGINE_CLASS_IGPU = 2,
  DEPZ_ENGINE_CLASS_NVIDIA = 3
  /* END engines.json engine_classes */
};
```

See [`depz_engine_class_t`](#depz_engine_class_t).

### depz_engine_info_t

```c
typedef struct {
  uint32_t struct_size;
  char slug[48];                 /* "onnx-cuda", "openvino-GPU.0", "tensorrt-fp16" */
  char kind[16];                 /* runtime: "onnx", "openvino", "tensorrt", "rknn" */
  char device[32];               /* the slug's tail ("" for a bare slug: mnn) */
  int32_t available;          /* this host can run it now */
  depz_status unavailable_code;  /* DEPZ_OK when available, else DEPZ_E_UNAVAILABLE */
  char precisions[32];           /* comma-separated: "fp32,fp16" */
  int32_t explicit_only;      /* runs only when asked for by name */
  char options[64];              /* comma-separated engine options it takes: "cpus,num_threads" */
  /* Appended (struct_size): the native SDK's engine packs (contracts/models/engines.json "packs"). */
  int32_t installed;             /* its plugin and its runtime's files are there (the runtime's version
                                    read from the file, nothing loaded); a program's engine: 1 */
  int32_t usable;                /* -1: not probed yet (depz_engine_probe, or the first open);
                                    0: probed and cannot run here; 1: probed and runs */
  char unavailable_reason[256];  /* "" when available; else why, naming the command that installs
                                    what is missing: "engine pack not installed: depz engines install cpu" */
  char runtime_version[32];      /* the vendor runtime's version as "major.minor.patch", "" when none:
                                    "1.26.0"; TensorRT 10.16.1.11 is "10.16.1" (the reference's form) */
  int32_t untested;              /* the runtime (its full version) is above the pack's
                                    runtime_versions.max_tested */
  /* Appended (struct_size). */
  int32_t hidden;                /* left out of what a host offers (engines.json "hidden"; Python:
                                    list_engines("available") leaves it out): built when asked for by
                                    name, and the rule may still pick one that is not explicit_only;
                                    also one not available on a platform of its engines.json
                                    "engine_platform_unoffered" row (OpenVINO on Android) */
  /* Appended (struct_size). */
  depz_engine_class_t engine_class;  /* DEPZ_ENGINE_CLASS_*: engines.json "engine_class" (an engine it
                                    does not name, a program's own: cpu) */
} depz_engine_info_t;
```

One engine the SDK knows and whether this host runs it. Python: EngineInfo.

### depz_engine_list

```c
typedef struct depz_engine_list depz_engine_list;
```

Every engine, in the order of contracts/models/engines.json (order_arm on
ARM); a snapshot of the host at the time of the call.

### depz_describe_engines

```c
DEPZ_INFERENCE_API depz_status depz_describe_engines(depz_context *ctx, depz_engine_list **out);
```

See [`depz_engine_list`](#depz_engine_list).

### depz_engine_list_count

```c
DEPZ_INFERENCE_API depz_status depz_engine_list_count(const depz_engine_list *l, size_t *n);
```

See [`depz_engine_list`](#depz_engine_list).

### depz_engine_list_at

```c
DEPZ_INFERENCE_API depz_status depz_engine_list_at(const depz_engine_list *l, size_t i, depz_engine_info_t *out);
```

See [`depz_engine_list`](#depz_engine_list).

### depz_engine_list_release

```c
DEPZ_INFERENCE_API void depz_engine_list_release(depz_engine_list *l);
```

See [`depz_engine_list`](#depz_engine_list).

## Engine packs: where the SDK's engines find their runtimes (`depz/inference.h`)

The SDK's engines are plugins (one per engine kind, shipped with the SDK);
the vendor runtimes they need (ONNX Runtime, ...) are components installed
into an engines directory by the fetcher (below, or the `depz engines` CLI).
Nothing here downloads on its own. The directories searched, in order:
those added with depz_engine_add_search_path; DEPZ_ENGINE_PATH (":"-separated,
";" on Windows; ignored in a privileged process: setuid / AT_SECURE); the
shared engines directory (~/.local/share/depz/engines; %LOCALAPPDATA%\depz\engines).
A directory holds &lt;dir>/\_runtimes/&lt;name>-&lt;version>-&lt;hash>/, or a runtime's
files themselves (a pip package's library folder). The search paths are
the process's, as the engine registry and the one ONNX Runtime a process
loads. The plugins come only from the SDK's own folder
(&lt;libdir>/depz-engines/), never from these directories.

### depz_engine_add_search_path

```c
DEPZ_INFERENCE_API depz_status depz_engine_add_search_path(const char *dir);
```

### depz_engine_probe

```c
DEPZ_INFERENCE_API depz_status depz_engine_probe(const char *slug, depz_engine_info_t *out);
```

Whether an engine runs here: loads its runtime and checks the device and
driver (the "usable" level; depz_describe_engines only looks at files).
Cached per process. out: as depz_engine_list_at's, with usable 0 or 1.

### depz_engines_options_t

```c
typedef struct {
  uint32_t struct_size;
  const char *engines_dir;       /* NULL: the shared engines directory */
  const char *index_mirror;      /* NULL: DEPZ_ENGINE_INDEX, else the manifest's URLs; a base URL
                                    (https://, file://) that serves the pinned files by name */
  const char *platform;          /* NULL: this host; "linux-x86_64", "linux-aarch64", "macos-arm64",
                                    "windows-amd64", "windows-arm64" (pack only: another host's) */
  const char *accept_licenses;   /* comma-separated licences accepted: "nvidia,rockchip" */
  const char *ref_id;            /* the SDK install that references what it installs; NULL:
                                    "depz-native-<version>" */
} depz_engines_options_t;
```

The fetcher. Zero-filled (struct_size set) = the defaults.

### depz_engines_options_init

```c
static inline void depz_engines_options_init(depz_engines_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
}
```

See [`depz_engines_options_t`](#depz_engines_options_t).

### depz_engines_list

```c
DEPZ_INFERENCE_API depz_status depz_engines_list(const depz_engines_options_t *o, char *json, size_t cap,
                                                 size_t *needed);
```

Every pack of the manifest for the platform: JSON into the caller's buffer
({"engines_dir", "platform", "packs": [{"name", "engines", "offered" (the
pack has files for the platform), "installed", "download_size", "disk_size",
"components": [{..., "source": "download" or "bundled"}]}]}). A bundled
component ships with the SDK (beside its plugins): installed when its file
is there, download_size 0.

### depz_engines_install

```c
DEPZ_INFERENCE_API depz_status depz_engines_install(const depz_engines_options_t *o, const char *packs,
                                                    depz_progress_event_fn progress, void *user);
```

Downloads (resuming an interrupted download), checks sha256 and size,
extracts the manifest's files and renames them into place, under the
directory's lock (another install holding it, of any DEPZ SDK, is waited
for: DEPZ_PROGRESS_DETAIL_WAITING_FOR_OTHER);
writes this install's ref file. progress (NULL: nobody is told; there is no context here):
DEPZ_PROGRESS_STEP_ENGINES, an item per file, its bytes, then checking and unpacking; nothing when all is
there. A cancel keeps the bytes that came for the next install and nothing half unpacked. packs: comma-separated.
A component this host cannot run (glibc, macOS, arch) is refused with the
reason (DEPZ_E_UNSUPPORTED_PLATFORM) before anything is downloaded. A
bundled component (it ships with the SDK) needs nothing: DEPZ_OK, nothing
written; its file missing from the SDK is DEPZ_E_NOT_FOUND. depz_engines_pack
adds nothing for it; depz_engines_verify hashes it.

### depz_engines_install_from

```c
DEPZ_INFERENCE_API depz_status depz_engines_install_from(const depz_engines_options_t *o, const char *archive,
                                                         depz_progress_event_fn progress, void *user);
```

Installs the packs an archive of depz_engines_pack names; no network. Every
file of the archive must be one this SDK's manifest pins for those packs on
this host (size and sha256); anything else, or a component the manifest
does not list, is refused before anything is installed.

### depz_engines_pack

```c
DEPZ_INFERENCE_API depz_status depz_engines_pack(const depz_engines_options_t *o, const char *packs,
                                                 const char *archive_path, depz_progress_event_fn progress, void *user);
```

Downloads and checks the packs' pinned files for o->platform (any
platform) and writes them, as downloaded, into an archive (tar) at
archive_path, for depz_engines_install_from on a host without network.

### depz_engines_verify

```c
DEPZ_INFERENCE_API depz_status depz_engines_verify(const depz_engines_options_t *o, size_t *checked);
```

Re-hashes every installed file. A difference: DEPZ_E_IO_ERROR, details
{"mismatched": [...]}. \*checked: the files hashed.

### depz_engines_prune

```c
DEPZ_INFERENCE_API depz_status depz_engines_prune(const depz_engines_options_t *o, size_t *removed);
```

Removes the components no ref file names (another SDK's ref keeps
them) and the completed downloads (an unfinished one stays, to resume);
only when called. \*removed: the components removed.

### DEPZ_MAX_REGION_SIZES

```c
#define DEPZ_MAX_REGION_SIZES 64
```

The most region sizes depz_model_support_t carries. Raising it changes the
struct's size: an ABI change (a contract test fails when a list is longer).

### depz_input_size_kind

```c
typedef int32_t depz_input_size_kind;
enum {
  DEPZ_INPUT_SIZE_LISTED = 0,    /* only the sizes given */
  DEPZ_INPUT_SIZE_ANY = 1        /* any size of the engine's multiple */
};
```

Which input sizes a model or a region may use (Python: "any" / "listed"):
depz_model_support_t's region_kind, depz_input_sizes_t's kind.

### depz_model_support_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t ok;
  char code[32];                 /* "" when ok, else an engines.json model_support code:
                                    "not_offered", "precision_not_verified", ... */
  char precision[8];             /* the precision the engine computes the model in (compat.json:
                                    "fp32", "fp16", "tf32"), "" for the engine's own default */
  int32_t verified;
  /* Appended (struct_size). */
  char reason[512];              /* "" when ok, else the sentence for people (Python: reason) */
  /* Appended (struct_size): the inputs a region of the variant's whole frame may use. */
  depz_input_size_kind region_kind; /* DEPZ_INPUT_SIZE_ANY: the region's own size;
                                    DEPZ_INPUT_SIZE_LISTED: one of region_sizes */
  int32_t region_size_count;     /* LISTED: the sizes; 0 with ANY (or none smaller) */
  int32_t region_sizes[DEPZ_MAX_REGION_SIZES][2]; /* (h, w) - height first, as Python's
                                    ModelSupport.region_sizes - smallest first */
  /* Appended (struct_size): the limits of a region and of a model input, in pixels at the model's
     density (contracts/models/engines.json region_limits; Python: ModelSupport.region_limits, a
     RegionLimits record, its fields without the region_limits_ prefix). */
  int32_t region_limits_min_width;          /* the narrowest region the helpers produce */
  int32_t region_limits_min_height;         /* the lowest */
  int32_t region_limits_good_width;         /* below these the networks measurably lose accuracy */
  int32_t region_limits_good_height;
  int32_t region_limits_input_multiple;     /* a network's input sides are multiples of it */
  int32_t region_limits_left_margin_max_px; /* columns of real scene left of a region in the input: */
  int32_t region_limits_left_margin_share;  /* min(left_margin_max_px, region width / left_margin_share) */
  /* Appended (struct_size): the smallest input the engine computes the model correctly at
     (compat.json min_input of the entry that decides the model on the engine; an input with a
     side below it is refused: below_min_input). 0, 0: no such floor. Python:
     ModelSupport.min_input, (h, w) or None. */
  int32_t min_input_height;
  int32_t min_input_width;
} depz_model_support_t;
```

Whether an engine may run a model at a size (contracts/models/engines.json
model_support). Pure: no download, says nothing about the host. Python:
ModelSupport.

### depz_model_support

```c
DEPZ_INFERENCE_API depz_status depz_model_support(depz_context *ctx, const char *slug, const char *variant,
                                                  const char *engine, int32_t in_w, int32_t in_h,
                                                  depz_model_support_t *out);
```

in_w, in_h: the model input; 0, 0: the variant's own size. variant NULL: none (the
rules of the family; a size then comes only from in_w, in_h). On the Rockchip NPU
(rknn-npu) and on mnn the answer depends on this board's processor
(/proc/device-tree/compatible): the files DEPZ built for it, the precision chosen
for it. On TensorRT it depends on GPU 0's compute capability (compat.json verified_on):
precision is the one offered for its arch, and a lower one offered for other archs
only is ok with verified 0.

### depz_model_default_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t has_default;           /* 0: no default for this engine on this host */
  char family[48];               /* the model family: "lite-any-stereo" */
  char variant[48];              /* its variant: "v2-s-640x384" */
} depz_model_default_t;
```

The model to run on engine when nobody chooses one, on this host: has_default 1 and the
family and variant (always a whole frame), or has_default 0 (family, variant "") - no
default for this engine on this host (the caller's applies: the catalog's recommended
model, default_for).
The Rockchip NPU (an engine of kind rknn): the prebuilt default of this board's
processor (contracts/models/prebuilt_sizes.json); else this board's default
(contracts/models/devices.json boards, depz_board_info's board) on the engines it
names. engine NULL: has_default 0. Pure data, a recommendation: the SDK never applies it
(depz_inference_create takes the model it is given). Fills \*out (struct_size set by
the caller). Python: default_model (engines.model_policy) -> (family, variant) or None.

### depz_model_default

```c
DEPZ_INFERENCE_API depz_status depz_model_default(depz_context *ctx, const char *engine, depz_model_default_t *out);
```

See [`depz_model_default_t`](#depz_model_default_t).

### depz_model_default_mono

```c
DEPZ_INFERENCE_API depz_status depz_model_default_mono(depz_context *ctx, depz_model_default_t *out);
```

The model for a depth source of one eye (a mono camera, or a monocular model on one eye of a
stereo camera), whatever the engine: the catalog's family whose default_for is
DEPZ_DEFAULT_FOR_MONO and its default_variant (contracts/models/catalog.json: Metric3D);
has_default 0 when the catalog names none. Pure data, as depz_model_default. Python:
default_model(engine_slug, mono=True).

Which model input sizes depz_inference_create's in_w, in_h accept for a model of the
catalog on engine: fills \*out (struct_size set by
the caller), as depz_model_support_t's region_kind / region_sizes.
kind DEPZ_INPUT_SIZE_ANY: any size whose sides are multiples of engines.json
region_limits.input_multiple (a classical matcher, or a network with a free-size file on an
engine that pins a shape at load); sizes then the catalog's, for reference.
kind DEPZ_INPUT_SIZE_LISTED: only the sizes given (the catalog's variants; on an engine that
runs only files built ahead for the device, the Rockchip NPU, the sizes DEPZ built for this
board's processor, none when the model is not offered there).
sizes[0 .. count): (h, w) - height first, as region_sizes and Python's (H, W) - the
variants' once each, in the catalog's order (the prebuilt list: smallest first); more than
DEPZ_MAX_INPUT_SIZES: DEPZ_E_INTERNAL.
engine NULL or "": the engine the default rule (depz_inference_create's) takes for the
model's recommended variant (else its first) on this host; when no installed engine may run
it: LISTED, the catalog's sizes (a classical matcher: ANY, the catalog's sizes). An engine
slug in any case; a slug whose kind engines.json does not know is taken as it is and pins
nothing: LISTED, the catalog's sizes (no error). Pure: no download.
ctx, slug or out NULL: DEPZ_E_INVALID_ARGUMENT. An unknown model: DEPZ_E_NOT_FOUND.
Python: input_size_support(slug, engine) -> ("any" | "listed", ((h, w), ...)).

### DEPZ_MAX_INPUT_SIZES

```c
#define DEPZ_MAX_INPUT_SIZES 64
```

Part of the ABI, never changed: depz_input_sizes_t's layout depends on it.

### depz_input_sizes_t

```c
typedef struct {
  uint32_t struct_size;
  depz_input_size_kind kind;
  int32_t count;                 /* sizes in use */
  int32_t sizes[DEPZ_MAX_INPUT_SIZES][2]; /* (h, w) - height first */
} depz_input_sizes_t;
```

See [`DEPZ_MAX_INPUT_SIZES`](#depz_max_input_sizes).

### depz_model_input_sizes

```c
DEPZ_INFERENCE_API depz_status depz_model_input_sizes(depz_context *ctx, const char *slug, const char *engine,
                                                      depz_input_sizes_t *out);
```

See [`DEPZ_MAX_INPUT_SIZES`](#depz_max_input_sizes).

### depz_engine_parse_slug

```c
DEPZ_INFERENCE_API depz_status depz_engine_parse_slug(const char *slug, char *buf, size_t cap, size_t *needed);
```

An engine slug's two parts: the JSON object {"kind": "&lt;kind>", "device_or_ep": "&lt;tail>"},
split at the first "-": the kind lowercased, the tail as it is ("openvino-GPU.0":
"openvino", "GPU.0"); a bare kind of ASCII letters, digits and "\_" has the tail ""
("MNN": "mnn", ""). Whether the engine exists is not asked: a well-formed slug of no
engine ("bogus") parses, and depz_model_support answers it unknown_engine,
depz_inference_create / depz_model_files DEPZ_E_INVALID_ARGUMENT (depz_describe_engines).
slug NULL or "", an empty part ("-", "a-", "-x"), a bare word of other characters, or not
ASCII: DEPZ_E_INVALID_ARGUMENT, the reference's message,
details {"engine": "&lt;slug>"} ("None" for NULL). buf: the buffer
rule of depz_last_error_details. Vectors: contracts/model-support/engine_slugs.json.
Python: parse_engine_slug (engines) -> (kind, device_or_ep).

### depz_model_is_cached

```c
DEPZ_INFERENCE_API depz_status depz_model_is_cached(depz_context *ctx, const char *slug, const char *variant,
                                                    const char *engine, int32_t in_w, int32_t in_h,
                                                    int32_t *is_cached);
```

Whether depz_inference_create with the same arguments starts from the cache, without the
network: the files of the engine are there. engine NULL: of any engine the default rule would
try (one whose file cannot be had gives way to the next; with the network the first engine's
file is still downloaded then).

### depz_model_download

```c
DEPZ_INFERENCE_API depz_status depz_model_download(depz_context *ctx, const char *slug, const char *variant,
                                                   const char *engine, int32_t in_w, int32_t in_h,
                                                   depz_progress_event_fn progress, void *user);
```

Downloads (and checks) the files of a model for an engine and size. Blocks.
Not offered: DEPZ_E_MODEL_NOT_OFFERED before anything is downloaded. The files
go to &lt;root>/models/ (the context's cache root: depz_context_cache_dir). A file's URL comes from the model registry's resolver
(https://depz.ai/api/public/get-model-file-link?slug=...), or, with the
context's depz_inference_config_t.model_index, &lt;model_index>/&lt;slug> (a mirror:
https://, file://; its files are checked against the same sha256 and size). A failed download:
DEPZ_E_DOWNLOAD_FAILED, nothing cached. progress (NULL: the context's): DEPZ_PROGRESS_STEP_DOWNLOAD, an
item per file that is not cached; nonzero cancels (DEPZ_E_ABORTED). What came of a file whose sha256
is known stays beside its place, never as the model, and the next call goes on from it; after 7 days
without one it is deleted.

### depz_model_files

```c
DEPZ_INFERENCE_API depz_status depz_model_files(depz_context *ctx, const char *slug, const char *variant,
                                                const char *engine, int32_t in_w, int32_t in_h, char *buf,
                                                size_t cap, size_t *needed);
```

The files depz_model_download fetches (and depz_inference_create runs) for the same
arguments: a JSON array of absolute paths under the context's cache root, the entry
point first ([] for a classical matcher). Python: download_model's return value.
Downloads nothing and does not need the files to be there; the request is checked as
depz_model_download checks it (DEPZ_E_MODEL_NOT_OFFERED, DEPZ_E_NOT_FOUND, ...).
Buffer rule as depz_last_error_details.

### depz_engine_cache_status_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t tensorrt_plans;
  int64_t tensorrt_bytes;
  int32_t tensorrt_opt_level;    /* 0-5; a description without one: 3 (TensorRT's own default);
                                    -1: no plan (Python None) */
} depz_engine_cache_status_t;
```

What the engine caches under the context's cache root hold for one model variant
(Python: engine_cache_status -> EngineCacheStatus): its TensorRT plans (any precision,
TensorRT version or GPU), their bytes with their descriptions, the optimization level
the newest was built with. Reads file names and the plans' descriptions only. An
unknown family or variant: DEPZ_E_NOT_FOUND.

### depz_engine_cache_status

```c
DEPZ_INFERENCE_API depz_status depz_engine_cache_status(depz_context *ctx, const char *family, const char *variant,
                                                        depz_engine_cache_status_t *out);
```

See [`depz_engine_cache_status_t`](#depz_engine_cache_status_t).

### depz_engine_caches_clear

```c
DEPZ_INFERENCE_API depz_status depz_engine_caches_clear(depz_context *ctx, const char *kinds, const char *family,
                                                        const char *variant, char *buf, size_t cap,
                                                        size_t *needed);
```

Deletes engine caches under the context's cache root (Python: clear_engine_caches);
downloaded models are kept. kinds: comma-separated engine kinds ("openvino", "onnx",
"tensorrt", "mnn": a program's own ONNX files converted on the device; the catalog's MNN
files are downloads, kept; "coreml" / "migraphx": ONNX Runtime's CoreML / MIGraphX compiled
models); NULL or "":
all, in that order. family and variant (both or neither): only
that variant's TensorRT plans and their descriptions; kinds must then be NULL or
"tensorrt". Checked in this order, nothing deleted on a failure: an unknown kind, one of
family / variant, another kind with a family (DEPZ_E_INVALID_ARGUMENT), an unknown family
or variant (DEPZ_E_NOT_FOUND). buf: a JSON array of what was deleted (the folders, or
the variant's files), buffer rule as depz_last_error_details, but the caches are cleared
BEFORE the list is written: a buffer that is too small gives DEPZ_E_INVALID_ARGUMENT
and \*needed with the caches already cleared, and the list is lost (buf NULL, cap 0:
clear without the list). A file that cannot be deleted does not stop the rest. Call it
with no engine running.

### depz_inference

```c
typedef struct depz_inference depz_inference;
```

### depz_inference_create

```c
DEPZ_INFERENCE_API depz_status depz_inference_create(depz_context *ctx, const char *slug, const char *variant,
                                                     const char *engine, int32_t in_w, int32_t in_h,
                                                     depz_progress_event_fn progress, void *user,
                                                     depz_inference **out);
```

Loads a model on an engine. Blocks (an engine build can take minutes).
slug and variant are required: there is no default model.
engine given: exactly that engine, or DEPZ_E_MODEL_NOT_OFFERED /
DEPZ_E_UNAVAILABLE; never another. engine NULL: the first engine of the
engines.json order that this host has, that is not explicit-only and for
which depz_model_support is ok and verified; none: DEPZ_E_UNAVAILABLE.
Downloads on first use (Python: build_inference): every refusal above (and a wrong
option, DEPZ_E_INVALID_ARGUMENT) comes before anything is downloaded; then the files
that are not cached are fetched exactly as depz_model_download fetches them (to
&lt;cache_dir>/models/, from model_index or the model registry, size and sha256 checked,
one process per file): a failed download (offline included) DEPZ_E_DOWNLOAD_FAILED,
nothing cached. progress (NULL: the context's): DEPZ_PROGRESS_STEP_DOWNLOAD as there; then
DEPZ_PROGRESS_STEP_PREPARE while the engine is created for a network (none for a classical matcher), with
DEPZ_PROGRESS_DETAIL_BUILDING while TensorRT makes the plan. With a function the engine is created on a
thread of the library and this one reports; the plan is built in a process of its own (depz_engine_build,
in depz-engines/ beside the plugins). A cancel returns DEPZ_E_ABORTED at once with nothing created, and ends
that process: nothing half written is ever taken for a plan. A program that ends during a build ends at once
too. One exception, logged as a warning when it happens: where that process cannot be started (the file is
missing, no cache folder, little free disk) the plan is built inside the program, which nothing can
interrupt: a cancel then returns at the build's end. Without a function: built on the calling thread.
A cached file costs only stat() calls. To run without network access, fetch first
with depz_model_download, or set model_index to a mirror (a local folder or server).

### DEPZ_CPUS_*

```c
enum {
  DEPZ_CPUS_DEFAULT = 0,  /* not given: the engine's default ("big" for mnn) */
  DEPZ_CPUS_BIG = 1,      /* the fastest cluster of a big.LITTLE CPU */
  DEPZ_CPUS_LITTLE = 2,   /* the slowest cluster */
  DEPZ_CPUS_ALL = 3,      /* every core the process may use */
  DEPZ_CPUS_LIST = 4      /* the cores of cpu_list */
};
```

Options of the engine that runs a model: contracts/models/engines.json
"options" of its kind (depz_engine_info_t.options names them). Zero-filled
(struct_size set) = the engine's defaults. The common knobs are fields;
an engine's own extras are named items with JSON values. An option the
engine does not take (a field set or an item), a name twice, or a wrong
value: DEPZ_E_INVALID_ARGUMENT before anything is loaded, the message and
details naming it (details: engine and options, or engine and option); a
name is never ignored. Append-only: a caller built against an older
header passes its smaller struct_size and gets the defaults for the rest.
A classical matcher (no engine) takes num_threads alone (engines.json
"classical_options"): the threads of the SDK's OpenCV, one number for the
process, decoding included; the disparity is the same at every number.
Python: build_inference(..., engine_options={"num_threads": 4,
"max_concurrent_runs": 2}).

### depz_engine_option_t

```c
typedef struct {
  uint32_t struct_size;
  const char *name;
  const char *value;
} depz_engine_option_t;
```

One engine-specific option: its name (one of engines.json "options" of the
engine's kind other than the fields' - "do_models_cache" (openvino),
"builder_optimization_level" (tensorrt), ...) and its value as JSON text:
"true", "3". cpus, num_threads and max_concurrent_runs are
fields, never items: an item of one of these names is that option's wrong
value (DEPZ_E_INVALID_ARGUMENT naming it, after the check that the engine
takes the option - how a binding passes a value the field cannot hold,
num_threads=0 or cpus="middle", to get the reference's error). tensorrt's
builder_optimization_level, not given: depz_inference_config_t's
tensorrt_opt_level (depz_inference_configure).
struct_size: sizeof(depz_engine_option_t) of the
header the caller was built with, the same in every item of the list
(another: DEPZ_E_UNSUPPORTED_VERSION).

### depz_engine_options_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t cpus;              /* DEPZ_CPUS_* (mnn) */
  int32_t cpu_list[64];      /* DEPZ_CPUS_LIST: core numbers */
  int32_t cpu_list_count;
  int32_t num_threads;       /* the threads inside one run (onnx, openvino,
                                mnn); 0: the default - the CPUs this process
                                may use (a container's quota and the
                                affinity, never the host's core count; the
                                fast cores of a big.LITTLE CPU), at most
                                engines.json default_threads.max */
  /* Appended (struct_size). */
  int32_t max_concurrent_runs;          /* the runs in flight at once (onnx,
                                           openvino, rknn); 0: the default */
  const depz_engine_option_t *items;    /* the engine's own extras */
  size_t count;                         /* items' count; 0: none */
} depz_engine_options_t;
```

See [`depz_engine_option_t`](#depz_engine_option_t).

### depz_inference_create_with_options

```c
DEPZ_INFERENCE_API depz_status depz_inference_create_with_options(depz_context *ctx, const char *slug,
                                                                  const char *variant, const char *engine,
                                                                  int32_t in_w, int32_t in_h,
                                                                  const depz_engine_options_t *options,
                                                                  depz_progress_event_fn progress, void *user,
                                                                  depz_inference **out);
```

As depz_inference_create, with engine options (NULL: none).

### depz_inference_release

```c
DEPZ_INFERENCE_API void depz_inference_release(depz_inference *inf);
```

See [`depz_inference_create_with_options`](#depz_inference_create_with_options).

### depz_inference_retain

```c
DEPZ_INFERENCE_API depz_inference *depz_inference_retain(depz_inference *inf);
```

One more reference (a stage that runs an inference holds one); returns inf.

### depz_inference_info_t

```c
typedef struct {
  uint32_t struct_size;
  char model[48];                /* model slug */
  char variant[48];
  char engine[48];               /* "" for an own model that names none */
  int32_t input_width, input_height;  /* 0, 0: any size (a classical matcher) */
  int32_t mono;                  /* a monocular depth model */
  int32_t outputs_depth;         /* gives depth itself, not disparity */
  /* Appended (struct_size). */
  int32_t max_concurrent_runs;   /* the runs its engine takes at once (the
                                    engine option max_concurrent_runs:
                                    depz_engine_session_parallel_runs; Python
                                    engine_info().max_concurrent_runs); 1 for
                                    a model without an engine. A pipeline
                                    keeps one frame more in flight. */
  /* Appended (struct_size). The model's disparity ceiling, input pixels: the catalog's
   * max_disparity_px when the catalog has a model of this slug, else the own model's
   * (depz_model_vtable_t.max_disparity_px); 0: no fixed ceiling or not known. Python:
   * DepthInferenceBase.max_disparity_px (None: 0). The depth stage's reliability filter
   * drops what is within range_margin of it (plus the canvas's right shift). */
  double max_disparity_px;
  /* Appended (struct_size). Its display name (Python InferenceBase.label): an own model's
   * depz_model_vtable_t.label, else the reference's rule - a classical matcher "SGBM (360x640)"
   * / "StereoBM (360x640)" (its input, h x w), a model on an engine "<slug> on <engine>", else
   * the slug. Cut to fit at a character boundary. */
  char label[128];
  /* Appended (struct_size). 1 when a disparity offset was measured to work with the model:
   * the catalog's disparity_offset_verified when the catalog has a model of this slug, else
   * 0 (an own model). Python: DepthInferenceBase.disparity_offset_verified. */
  int32_t disparity_offset_verified;
} depz_inference_info_t;
```

What an inference runs.

### depz_inference_info

```c
DEPZ_INFERENCE_API depz_status depz_inference_info(const depz_inference *inf, depz_inference_info_t *out);
```

See [`depz_inference_info_t`](#depz_inference_info_t).

### depz_inference_infer

```c
DEPZ_INFERENCE_API depz_status depz_inference_infer(depz_inference *inf, const depz_image_t *left,
                                                    const depz_image_t *right, float *out,
                                                    int32_t out_stride_bytes);
```

Runs the model once on a canvas pair: BGR8 images of the model's input size
(any size when it has none); right NULL for a mono model. out: F32 of the
size of left, caller-owned, out_stride_bytes its row stride: disparity in
canvas pixels, or depth in metres when outputs_depth. Blocks. What the depth
stage calls on every frame.

### depz_inference_warmup

```c
DEPZ_INFERENCE_API depz_status depz_inference_warmup(depz_inference *inf);
```

The engine's first run (Python DepthInferenceBase.warmup: one run with every
input zero; a GPU's or NPU's first compile happens here). Blocks. An own
model without warmup: nothing. What the depth stage calls before the first
frame.

### depz_inference_set_intrinsics

```c
DEPZ_INFERENCE_API depz_status depz_inference_set_intrinsics(depz_inference *inf, double fx, double fy, double cx,
                                                             double cy);
```

The canvas intrinsics in px (Python DepthInferenceBase.set_intrinsics):
the models that use them (Metric3D: its metric depth) keep them; the
others ignore them. What the depth stage calls when the canvas changes.

### depz_inference_control_set_number

```c
DEPZ_INFERENCE_API depz_status depz_inference_control_set_number(depz_inference *inf, const char *name,
                                                                 double value);
```

Sets one of the model's controls (Python: the model's control_set, SgbmInference's
block_size): the controls a pipeline's DEPZ_SCOPE_INFERENCE reaches on the depth stage
that runs this inference - the same values, the same coercion (clamped, snapped) and the
same errors as depz_control_set_number / \_text with that scope: a name the model has not
(an own model's: its vtable's control\_\*): DEPZ_E_NOT_FOUND; a value it does not take, a read-only control:
DEPZ_E_INVALID_ARGUMENT. \_text for an enum of words, \_number otherwise. Waits for a
running infer; the next one runs with the value. inf, name or value NULL:
DEPZ_E_INVALID_ARGUMENT.

### depz_inference_control_set_text

```c
DEPZ_INFERENCE_API depz_status depz_inference_control_set_text(depz_inference *inf, const char *name,
                                                               const char *value);
```

See [`depz_inference_control_set_number`](#depz_inference_control_set_number).

### depz_inference_control_get

```c
DEPZ_INFERENCE_API depz_status depz_inference_control_get(depz_inference *inf, const char *name,
                                                          depz_control_t *out);
```

One of the model's controls with the value in force (Python: the model's control_get), also
after a pipeline's DEPZ_SCOPE_INFERENCE or depz_depth_stage_fit_scale changed it: the record
of depz_control_get with that scope. Errors and waiting as the set.

### depz_running_engine_info_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t has_engine;            /* 0: a model without an engine (a classical matcher, an own
                                    model that reports none); the rest "" / -1 */
  char slug[48];                 /* the engine's slug: "tensorrt-fp16" */
  char precision[8];             /* "fp16" / "fp32"; "": the runtime's default for the device
                                    (OpenVINO without a precision, ONNX Runtime). A TensorRT FP16
                                    build that failed its check: "fp32" */
  int32_t fp32_layers;           /* TensorRT: the layers an FP16 build kept in FP32; -1: other engines */
  int32_t total_layers;          /* TensorRT: the plan's layers; -1: other engines */
  int32_t opt_level;             /* TensorRT: the builder optimization level (0-5); -1: other engines */
  int32_t max_concurrent_runs;   /* the runs in flight at once (the engine option
                                    max_concurrent_runs: the engine's pool,
                                    depz_engine_session_parallel_runs); 1 when has_engine is 0 */
} depz_running_engine_info_t;
```

What a model's engine really runs as: the precision a TensorRT plan was
built in, its layers kept in FP32, its optimization level, which the slug
alone does not say. Python: InferenceBase.engine_info() ->
RunningEngineInfo, None when has_engine is 0. "" and -1 are Python's None.

### depz_inference_engine_info

```c
DEPZ_INFERENCE_API depz_status depz_inference_engine_info(const depz_inference *inf,
                                                          depz_running_engine_info_t *out);
```

Fills \*out (struct_size set by the caller). Vectors: contracts/engine-info/.

## Extensions: an own engine (`depz/inference.h`)

An engine runs model files: Python InferenceEngine (input_shapes, submit,
shutdown). A registered engine is one more engine of
depz_describe_engines and of depz_engine_open, by its slug. The registry is
the process's (Python: the engine registry). Vtable rules: depz.h,
Extensions.

### depz_tensor_type

```c
typedef int32_t depz_tensor_type;
enum { DEPZ_TENSOR_F32 = 1, DEPZ_TENSOR_F16 = 2, DEPZ_TENSOR_U8 = 3, DEPZ_TENSOR_I32 = 4, DEPZ_TENSOR_I64 = 5 };
```

### depz_tensor_t

```c
typedef struct {
  uint32_t struct_size;
  depz_tensor_type type;
  int32_t rank;                  /* 0..8 */
  int64_t shape[8];              /* -1: a dimension of any size */
  void *data;
  size_t size_bytes;
} depz_tensor_t;
```

A tensor: dense, row-major. For a shape only (depz_engine_session_input),
data is NULL and size_bytes 0.

### depz_output_alloc_fn

```c
typedef void *(*depz_output_alloc_fn)(void *alloc_user, size_t i, const depz_tensor_t *output);
```

The library's buffer for output i of a run whose outputs the engine sizes
(depz_engine_vtable_t.run_outputs): output carries the type, rank and
shape the run gave (its data and size_bytes are not read). It returns
memory for exactly those (size_bytes of a dense row-major tensor), owned
by the library; NULL with the thread's last error set (an index out of
order, a second call for one output, a bad type, rank or dimension): the
engine returns that error's code (depz_last_error) and writes nothing.

### depz_engine_vtable_t

```c
typedef struct {
  uint32_t struct_size;
  const char *slug;              /* "my-npu": unique among the engines; copied */
  const char *kind;              /* the runtime, "custom" when NULL; copied */
  const char *precisions;        /* comma-separated, "fp32" when NULL; copied */
  void *user;
  /* Whether this host can run it now. NULL: always. */
  int32_t (*is_available)(void *user);
  /* Loads a model file; *session: the engine's own state for it. Required. */
  depz_status (*open)(void *user, const char *model_path, void **session);
  /* The model's inputs, in declared order (Python input_shapes). */
  size_t (*input_count)(void *session);
  depz_status (*input_at)(void *session, size_t i, depz_tensor_t *out);
  /* One run: reads the inputs, writes the outputs' data (buffers of the
   * caller, of the sizes the model gives). Blocks. Required. */
  depz_status (*run)(void *session, const depz_tensor_t *inputs, size_t n_inputs,
                     depz_tensor_t *outputs, size_t n_outputs);
  /* Frees a session. Required. */
  void (*close)(void *session);
  /* The engine is unregistered and no session is left: free user. */
  void (*release)(void *user);
  /* Appended (struct_size). NULL: open with no options only. options_json:
   * the engine's options, a JSON object ("{}" for none): the SDK's onnx
   * engines take "num_threads" (ONNX Runtime's intra-op threads, the CPU
   * provider; default: the CPUs this process may use, at most
   * engines.json default_threads.max), "max_concurrent_runs" (the runs at
   * once, default 1) and "input_shape" (the shape input_at reports for an
   * input of its rank whose dimensions are free; ONNX Runtime takes any
   * shape at run time);
   * the openvino engines "num_threads" (INFERENCE_NUM_THREADS, the CPU
   * device), "max_concurrent_runs" (the runs at once, default 2), "precision"
   * ("fp32" / "fp16"; absent: the device's default), "cache_dir" (the SDK
   * cache root: compiled blobs in <cache_dir>/openvino; absent: no cache),
   * "do_models_cache" (false: no cache) and "input_shape" (pins every input
   * of its rank), as the reference's OpenVINOEngine;
   * mnn takes "cpus" ("big", "little", "all" or a list of core numbers),
   * "num_threads" (MNN's threads; default: the cores of cpus, no more than
   * the process may use) and "precision" ("fp32", "fp16"), and runs
   * a prebuilt .mnn file (no converter in the native SDK). The onnx,
   * openvino and mnn engines also take "output_name": the session has that
   * one output of the model (a name it does not have: DEPZ_E_NOT_FOUND), as
   * the reference's engines run one; without it, every output of the model,
   * in declared order (the reference runs the first). */
  depz_status (*open_with_options)(void *user, const char *model_path, const char *options_json, void **session);
  /* The runs worth making at once on this session (N slots sharing the
   * model's weights). NULL: 1. */
  int32_t (*parallel_runs)(void *session);
  /* Binds caller-owned buffers to a slot once, then run_bound runs it with
   * no allocation; runs of different slots may be concurrent. NULL: the
   * library keeps the tensors and calls run. */
  depz_status (*bind)(void *session, int32_t slot, const depz_tensor_t *inputs, size_t n_inputs,
                      depz_tensor_t *outputs, size_t n_outputs);
  depz_status (*run_bound)(void *session, int32_t slot);
  /* Appended (struct_size). The session's outputs, in declared order, as
   * input_count / input_at: type, rank and shape, -1 for a dimension the
   * model leaves free until a run; rank 0 when the engine knows the shape
   * only after a run (mnn). NULL: the engine lists no outputs. Neither count
   * has a status: one that fails sets its error with depz_error_set, and the
   * call that asked fails with it (as a source's camera_controls_count). */
  size_t (*output_count)(void *session);
  depz_status (*output_at)(void *session, size_t i, depz_tensor_t *out);
  /* Appended (struct_size). What the session runs as (depz_engine_session_running_info,
   * and depz_inference_engine_info of a model on it; the library sets struct_size,
   * has_engine 1 and slug, the rest "" / -1, before the call). NULL: the slug and the
   * "precision" option the session was opened with, if any (Python
   * InferenceEngine.engine_info's default). Called on the thread of the caller of
   * those functions, possibly while a run of the session is under way. A failure
   * status fails the call with that status and the message the callback set
   * (depz_error_set). */
  depz_status (*running_info)(void *session, depz_running_engine_info_t *out);
  /* Appended (struct_size). One run whose outputs the engine sizes
   * (depz_engine_session_run_outputs): reads the inputs, runs, then for each
   * output in order (output_count of them) calls alloc(alloc_user, i, its
   * type, rank and shape) once and writes the output's data into the buffer
   * it returns. For an output of a free dimension (-1 or rank 0 in
   * output_at): its shape is the run's. A run whose output breaks the
   * model's rule (empty, or not of the declared rank and static dimensions;
   * the reference's checked_output) fails DEPZ_E_INTERNAL with the details
   * "shape" (the run's) and "declared" (output_at's, -1 for a free
   * dimension; null for rank 0) before any alloc of that output. Blocks;
   * thread-safe as run. NULL: the library allocates the outputs of
   * output_at (each dimension known; else DEPZ_E_NOT_IMPLEMENTED) and calls
   * run. */
  depz_status (*run_outputs)(void *session, const depz_tensor_t *inputs, size_t n_inputs,
                             depz_output_alloc_fn alloc, void *alloc_user);
} depz_engine_vtable_t;
```

### depz_engine_register

```c
DEPZ_INFERENCE_API depz_status depz_engine_register(const depz_engine_vtable_t *vt);
```

A slug that is taken: DEPZ_E_INVALID_ARGUMENT.

### depz_engine_unregister

```c
DEPZ_INFERENCE_API depz_status depz_engine_unregister(const char *slug);
```

Takes it out of the registry; its open sessions stay valid. Unknown: DEPZ_E_NOT_FOUND.

### depz_engine_session

```c
typedef struct depz_engine_session depz_engine_session;
```

A model file loaded on an engine: what an own model (below) runs. A slug that is no
engine (neither the SDK's nor a registered one): DEPZ_E_INVALID_ARGUMENT, details
{"engine": slug} (Python make_engine: invalid_argument).

### depz_engine_open

```c
DEPZ_INFERENCE_API depz_status depz_engine_open(const char *engine, const char *model_path,
                                                depz_engine_session **out);
```

See [`depz_engine_session`](#depz_engine_session).

### depz_engine_session_input_count

```c
DEPZ_INFERENCE_API depz_status depz_engine_session_input_count(const depz_engine_session *s, size_t *n);
```

See [`depz_engine_session`](#depz_engine_session).

### depz_engine_session_input

```c
DEPZ_INFERENCE_API depz_status depz_engine_session_input(const depz_engine_session *s, size_t i,
                                                         depz_tensor_t *out);
```

See [`depz_engine_session`](#depz_engine_session).

### depz_engine_session_run

```c
DEPZ_INFERENCE_API depz_status depz_engine_session_run(depz_engine_session *s, const depz_tensor_t *inputs,
                                                       size_t n_inputs, depz_tensor_t *outputs,
                                                       size_t n_outputs);
```

A tensor whose shape is more bytes than memory can hold: DEPZ_E_INVALID_ARGUMENT
(as in \_bind and \_run_outputs).
DEPZ_E_ENGINE_STALLED: the run was given up on and may still end: keep its
buffers (these, or the slot's bound ones) for the rest of the process.

### depz_engine_session_release

```c
DEPZ_INFERENCE_API void depz_engine_session_release(depz_engine_session *s);
```

See [`depz_engine_session_run`](#depz_engine_session_run).

### depz_engine_open_with_options

```c
DEPZ_INFERENCE_API depz_status depz_engine_open_with_options(const char *engine, const char *model_path,
                                                             const char *options_json, depz_engine_session **out);
```

As depz_engine_open, with the engine's options (JSON object; NULL: none).

### depz_engine_session_running_info

```c
DEPZ_INFERENCE_API depz_status depz_engine_session_running_info(const depz_engine_session *s,
                                                                depz_running_engine_info_t *out);
```

What the session runs as (Python InferenceEngine.engine_info): the engine
vtable's running_info, or its default.

### depz_engine_session_parallel_runs

```c
DEPZ_INFERENCE_API depz_status depz_engine_session_parallel_runs(const depz_engine_session *s, int32_t *n);
```

The runs worth making at once (the engine's slots), at least 1.

### depz_engine_session_bind

```c
DEPZ_INFERENCE_API depz_status depz_engine_session_bind(depz_engine_session *s, int32_t slot,
                                                        const depz_tensor_t *inputs, size_t n_inputs,
                                                        depz_tensor_t *outputs, size_t n_outputs);
```

Binds the caller's buffers to slot (0 .. parallel_runs-1) once; they stay
the caller's and must outlive the binding (a later bind replaces it).

### depz_engine_session_run_bound

```c
DEPZ_INFERENCE_API depz_status depz_engine_session_run_bound(depz_engine_session *s, int32_t slot);
```

Runs a bound slot: no allocation in the library. Thread-safe across slots.

### depz_engine_session_output_count

```c
DEPZ_INFERENCE_API depz_status depz_engine_session_output_count(const depz_engine_session *s, size_t *n);
```

The session's outputs (what run and bind take, in this order): their
count, and each one's type, rank and shape (-1: free until a run; rank 0:
known only after a run; data NULL). An engine that lists no outputs: count 0, and
depz_engine_session_output DEPZ_E_INVALID_ARGUMENT. Python: the outputs
of the reference's engines (one: output_name, else the first).

### depz_engine_session_output

```c
DEPZ_INFERENCE_API depz_status depz_engine_session_output(const depz_engine_session *s, size_t i,
                                                          depz_tensor_t *out);
```

See [`depz_engine_session_output_count`](#depz_engine_session_output_count).

### depz_engine_outputs

```c
typedef struct depz_engine_outputs depz_engine_outputs;
```

The outputs of one run, in the library's memory, of the shapes the run
gave: what depz_engine_session_run_outputs returns.

### depz_engine_session_run_outputs

```c
DEPZ_INFERENCE_API depz_status depz_engine_session_run_outputs(depz_engine_session *s, const depz_tensor_t *inputs,
                                                               size_t n_inputs, depz_engine_outputs **out);
```

One run whose outputs the library allocates, so that an output whose
shape the model leaves free until a run (a data-dependent dimension: -1
or rank 0 in depz_engine_session_output) comes back whole (Python
InferenceEngine.submit's array). Blocks; thread-safe as
depz_engine_session_run. An output that breaks the model's rule (empty,
or not of its declared rank and static dimensions) fails the run with
DEPZ_E_INTERNAL, details "shape" and "declared" (the reference's
checked_output); the session goes on. An engine without the vtable's
run_outputs: its outputs of output_at, each dimension known (else
DEPZ_E_NOT_IMPLEMENTED). \*out: NULL on failure.

### depz_engine_outputs_count

```c
DEPZ_INFERENCE_API depz_status depz_engine_outputs_count(const depz_engine_outputs *o, size_t *n);
```

See [`depz_engine_session_run_outputs`](#depz_engine_session_run_outputs).

### depz_engine_outputs_at

```c
DEPZ_INFERENCE_API depz_status depz_engine_outputs_at(const depz_engine_outputs *o, size_t i, depz_tensor_t *out);
```

Output i: type, rank, shape and data (the handle's: valid until
depz_engine_outputs_release; size_bytes of them).

### depz_engine_outputs_release

```c
DEPZ_INFERENCE_API void depz_engine_outputs_release(depz_engine_outputs *o);
```

See [`depz_engine_outputs_at`](#depz_engine_outputs_at).

## Extensions: an own model (`depz/inference.h`)

### depz_model_vtable_t

```c
typedef struct {
  uint32_t struct_size;
  const char *slug;              /* the model's name; copied */
  const char *variant;           /* NULL: ""; copied */
  const char *engine;            /* the engine it runs on, for information; NULL: ""; copied */
  int32_t input_width, input_height;  /* 0, 0: any size */
  int32_t mono;                  /* a monocular model: infer gets right = NULL */
  int32_t outputs_depth;         /* infer writes depth in metres, not disparity */
  void *user;
  /* Once before the first frame. NULL: nothing. */
  depz_status (*warmup)(void *user);
  /* The canvas intrinsics, when they change. NULL: not needed. */
  depz_status (*set_intrinsics)(void *user, double fx, double fy, double cx, double cy);
  /* As depz_inference_infer. A stereo model given no right eye there gets right = NULL and
   * decides itself. Required. */
  depz_status (*infer)(void *user, const depz_image_t *left, const depz_image_t *right, float *out,
                       int32_t out_stride_bytes);
  /* The last reference went: free user. */
  void (*release)(void *user);
  /* Appended (struct_size). The runs its engine computes at once (Python:
   * InferenceBase.parallel_runs; depz_inference_info_t.max_concurrent_runs); 0: 1.
   * With the asynchronous four below it is the depth stage's parallel_runs: a
   * pipeline without pipeline_depth keeps max_concurrent_runs + 1 frames in flight,
   * as the reference. Without them (infer only) the stage runs one frame at a time,
   * whatever it says. */
  int32_t max_concurrent_runs;
  /* Appended (struct_size). depz_inference_engine_info (the library sets struct_size,
   * has_engine 0, "" and -1 before the call). NULL: has_engine 0 (Python
   * InferenceBase.engine_info's default: None). Called on the thread of
   * depz_inference_engine_info's caller, never during warmup, set_intrinsics or infer
   * of the same inference (the library holds the inference's lock). A failure status
   * fails the call with that status and the message the callback set (depz_error_set). */
  depz_status (*engine_info)(void *user, depz_running_engine_info_t *out);
  /* Appended (struct_size). The model's disparity ceiling, input pixels (Python
   * MAX_DISPARITY_PX); 0: no fixed ceiling or not known. A slug of the catalog takes the
   * catalog's instead (Python _catalog_fact): depz_inference_info_t.max_disparity_px. */
  double max_disparity_px;
  /* Appended (struct_size). The model's display name (Python InferenceBase.label;
   * depz_inference_info_t.label, depz_pipeline_info_t.model_label); NULL or "": the
   * default rule (depz_inference_info_t.label); copied (a longer one is cut to 127 bytes
   * where it is reported). */
  const char *label;
  /* Appended (struct_size). Asynchronous runs: the pipeline's path (frames in flight,
   * pipeline_depth). All four, or none (a partial set: depz_inference_create_custom
   * DEPZ_E_INVALID_ARGUMENT, details {"vtable": "submit,wait,complete,cancel",
   * "missing": [...]}). infer stays required either way: depz_inference_infer and a
   * model without the four use it.
   *
   * Every run that submit started (DEPZ_OK) ends with exactly one complete or exactly
   * one cancel, never both, never neither; a failing submit starts no run (*run is
   * ignored, neither follows). *run is the program's, opaque, may be NULL. Runs are
   * waited and completed in submit order (FIFO) and the frames come out in order.
   * release is called only after every run has ended. The library's thread that waits
   * and completes the runs is joined by the inference's last depz_inference_release;
   * one exception: a last release made on that thread itself (from complete or
   * cancel) cannot join it - the thread then ends the runs left, calls release and
   * ends on its own, after depz_inference_release has returned.
   *
   * submit (Python: InferenceBase.submit -> its future): on the pipeline's worker,
   * under the inference's lock (the model's controls as they are then; never at the
   * same time as warmup, set_intrinsics, engine_info or infer). Returns once the run
   * is queued, without waiting for its result; it may block only for the engine's own
   * admission. The library submits up to the pipeline's pipeline_depth frames (the
   * reference's: more than max_concurrent_runs when the program asks for it); a run
   * the engine cannot start yet waits in the program's queue, as the reference's
   * engines do. left / right: the library's copies of the canvases, valid until this
   * run's complete or cancel returns (right NULL for a mono model). A run uses the
   * intrinsics in force at its submit.
   *
   * wait (Python: the future's wait): on the library's run thread, not under the
   * lock; timeout_ms 0..N (never unbounded: a stop is seen between two waits).
   * DEPZ_OK: done; DEPZ_E_TIMEOUT: not yet; any other status: the run failed - the
   * frame fails with it (the message through depz_error_set), complete is not
   * called, the library calls cancel to end the run.
   *
   * complete (Python: future.result(), then postprocess): once, on the thread of
   * this run's wait, after wait gave DEPZ_OK: writes the map as infer does and ends
   * the run. A failure fails that frame only.
   *
   * wait and complete may overlap submit of a later run and the waits of the
   * library's other runs: the program must be safe for that.
   *
   * cancel (Python: the dropped future): ends a run whose frame was dropped (a seek,
   * a rebuild, stop) or whose wait failed; on the run thread, never at the same time
   * as wait or complete of the same run; no complete follows. */
  depz_status (*submit)(void *user, const depz_image_t *left, const depz_image_t *right, void **run);
  depz_status (*wait)(void *user, void *run, int32_t timeout_ms);
  depz_status (*complete)(void *user, void *run, float *out, int32_t out_stride_bytes);
  void (*cancel)(void *user, void *run);
  /* Appended (struct_size). What its depth is (DEPZ_DEPTH_OUTPUT_*; Python
   * DepthInferenceBase.DEPTH_OUTPUT): with outputs_depth, metres or an affine function of
   * the inverse depth (depz_pipeline_info_t.depth_scale_kind "relative", the fit of
   * depz_depth_stage_fit_scale). A slug of the catalog takes the catalog's instead (Python
   * _catalog_fact). Another value: depz_inference_create_custom DEPZ_E_INVALID_ARGUMENT. */
  depz_depth_output depth_output;
  /* Appended (struct_size). A metric model whose depth is metres only with the canvas's
   * focal length (set_intrinsics; Python DepthInferenceBase.METRIC_NEEDS_INTRINSICS): on a
   * canvas without one its depth is "relative" and the depth stage logs it once. */
  int32_t metric_needs_intrinsics;
  /* Appended (struct_size). The model's controls (Python: the model's ControlOwner
   * controls / control_get / control_set): the depth stage's DEPZ_SCOPE_INFERENCE,
   * depz_inference_control_set_*, and the scale of a monocular model (its depth_scale /
   * depth_offset: depz_depth_stage_fit_scale, _reset_scale).
   * - control_count / control_at: both or neither (a partial pair:
   *   depz_inference_create_custom DEPZ_E_INVALID_ARGUMENT, details {"vtable":
   *   "control_count,control_at", "missing": [...]}). The declarations (all but the value)
   *   are read once, at depz_inference_create_custom, and are the inference's for its
   *   life; control_at gives the current value (has_value) at every read. A declaration
   *   the library cannot take (no name, two of one name, an unknown type, an enum
   *   without members): DEPZ_E_INVALID_ARGUMENT there, details {"control": name}.
   *   control_count has no status: one that fails sets its error with depz_error_set
   *   (create then fails with it).
   * - control_enum_member: member i (< enum_count) of an enum control; required when
   *   one is listed (else DEPZ_E_INVALID_ARGUMENT at create).
   * - control_set_number / control_set_text: the value after the library's coercion
   *   (the declaration's range, grid, members: the reference's ControlOwner._coerce), a
   *   number, or a text for an enum of words. A status other than DEPZ_OK refuses it
   *   (the message through depz_error_set). NULL: every control is read-only.
   * Each is called under the inference's lock, never at the same time as warmup,
   * set_intrinsics, infer, submit or engine_info: a value set lands between two runs.
   * A run applies the values in force at its submit (or infer); a model that reads
   * them later (its complete) says which with complete_with_scale, else its depth is
   * not used for the fit if they changed meanwhile. NULL: no controls. */
  size_t (*control_count)(void *user);
  depz_status (*control_at)(void *user, size_t i, depz_control_t *out);
  depz_status (*control_enum_member)(void *user, const char *name, size_t i, depz_enum_member_t *out);
  depz_status (*control_set_number)(void *user, const char *name, double value);
  depz_status (*control_set_text)(void *user, const char *name, const char *value);
  /* Appended (struct_size). For a model that applies its depth_scale / depth_offset in
   * complete (Python: postprocess) and not as they were at the submit: called in place of
   * complete, by its rules, and also gives the two values this map was made with, so that
   * depz_depth_stage_fit_scale can use it when they changed while the run was in flight.
   * Left as they come (NaN): not known, as after complete. Needs submit, wait, complete and
   * cancel (without them it is not called). NULL: complete. */
  depz_status (*complete_with_scale)(void *user, void *run, float *out, int32_t out_stride_bytes,
                                     double *depth_scale, double *depth_offset);
} depz_model_vtable_t;
```

A depth model of the program's: Python DepthInferenceBase (input_size,
warmup, set_intrinsics, submit + postprocess as one infer). It becomes an
inference like one of the catalog: the depth stage runs it.

### depz_inference_create_custom

```c
DEPZ_INFERENCE_API depz_status depz_inference_create_custom(depz_context *ctx, const depz_model_vtable_t *vt,
                                                            depz_inference **out);
```

\==== Preparing ahead and the self-check ====================================
What the command `depz-camera prepare` and `depz-camera check` call.

### depz_prepare_options_t

```c
typedef struct {
  uint32_t struct_size;
  const char *model;             /* a model of the catalog; NULL: the recommended one of the engine on this
                                    computer (depz_model_default), else the catalog's for two eyes */
  const char *variant;           /* NULL: the model's recommended variant, else its only one */
  const char *engine;            /* NULL: the first that runs the model here, as depz_inference_create */
  int32_t in_w, in_h;            /* the model input; 0, 0: the variant's own size */
  const char *accept_licenses;   /* the licences of engine packs the person accepted, comma-separated:
                                    "nvidia,rockchip"; NULL: none. The library never accepts one itself */
  const char *engines_dir;       /* where a missing pack is installed; NULL: the shared engines directory */
  const char *index_mirror;      /* as depz_engines_options_t's */
} depz_prepare_options_t;
```

What to prepare. Zero-filled (struct_size set): what is recommended on this computer.

### depz_prepare_options_init

```c
static inline void depz_prepare_options_init(depz_prepare_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
}
```

See [`depz_prepare_options_t`](#depz_prepare_options_t).

### depz_prepared_t

```c
typedef struct {
  uint32_t struct_size;
  char model[48];
  char variant[48];
  char engine[48];               /* "" for a classical matcher: it needs none */
  int32_t in_w, in_h;            /* 0, 0: any size (a classical matcher) */
  char installed_pack[48];       /* the engine pack this call installed; "" when none was missing */
  char licence[64];              /* the model's licence and where its text is, as depz_model_info_t: the */
  char licence_url[256];         /* download itself is the model alone */
} depz_prepared_t;
```

What was prepared.

### depz_prepare_model

```c
DEPZ_INFERENCE_API depz_status depz_prepare_model(depz_context *ctx, const depz_prepare_options_t *options,
                                                  depz_progress_event_fn progress, void *user, depz_prepared_t *out);
```

Does now what the first start with a model would do, so that the start itself needs no network and
no waiting: installs the engine's pack when it is missing (depz_engines_install), downloads the
model (depz_model_download), creates it on the engine once (depz_inference_create: a TensorRT plan
is built and kept) and frees it. Blocks, up to minutes. All there already: a second or two, no network.
An unknown model or one the engine does not run is refused before anything is downloaded. A pack
whose licence is not in accept_licenses is refused as by depz_engines_install: DEPZ_E_INVALID_ARGUMENT,
details {"component", "licence", "url"}. progress (NULL: the context's function): the steps
DEPZ_PROGRESS_STEP_ENGINES, \_DOWNLOAD and \_PREPARE, those that are needed; nonzero cancels
(DEPZ_E_ABORTED; what came of a download stays for the next call). options NULL: the defaults.

### depz_check_status

```c
typedef int32_t depz_check_status;
enum {
  DEPZ_CHECK_OK = 0,
  DEPZ_CHECK_INFO = 1,           /* a fact, neither good nor bad */
  DEPZ_CHECK_WARN = 2,           /* something does not work or may not; the rest does */
  DEPZ_CHECK_FAIL = 3            /* the SDK cannot do its work here until this is repaired */
};
```

What one look of the self-check found.

### depz_check_options_t

```c
typedef struct {
  uint32_t struct_size;
  const char *expect_engine;     /* the engine this installation is for ("rknn", "tensorrt", "cuda", "cpu",
                                    "openvino", "mnn", "dml", "coreml", "migraphx") or an engine's slug; NULL: the
                                    board's own, else any. Not there: a failure */
  depz_switch camera_scan;       /* ask what each attached camera is (its identity); DEPZ_SWITCH_OFF: list
                                    them only; default on */
} depz_check_options_t;
```

See [`depz_check_status`](#depz_check_status).

### depz_check_options_init

```c
static inline void depz_check_options_init(depz_check_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
}
```

See [`depz_check_status`](#depz_check_status).

### depz_check_item_t

```c
typedef struct {
  uint32_t struct_size;
  depz_check_status status;
  const char *id;                /* what was looked at: "host", "engines", "engine_expected", "gpu_engine",
                                    "npu_runtime", "npu_driver", "stand_in_camera", "cameras",
                                    "camera_identity", "camera_not_listed", "camera_access", "camera_rule",
                                    "camera_scan", "model_cache", "disk" */
  const char *code;              /* which case of it, for programs: "no_permission"; "" when there is one only */
  const char *message;           /* a sentence for people */
  const char *fix;               /* the one command that repairs it, or what to do; "" when nothing is wrong */
} depz_check_item_t;
```

One line of the report. The texts are UTF-8, never NULL ("" when there is none) and live as long as
the report.

### depz_check_report

```c
typedef struct depz_check_report depz_check_report;
```

### depz_check

```c
DEPZ_INFERENCE_API depz_status depz_check(depz_context *ctx, const depz_check_options_t *options,
                                          depz_check_report **out);
```

Looks at this computer: what is installed for the SDK, what is missing, and what repairs it. Writes
nothing, uses no network, opens no camera's stream; of a camera it reads the identity only and changes
nothing in it. Blocks a few seconds at most. What is wrong is in the report, not in the status:
DEPZ_OK whenever the look itself succeeded. options NULL: the defaults.

### depz_check_report_count

```c
DEPZ_INFERENCE_API depz_status depz_check_report_count(const depz_check_report *r, size_t *n);
```

See [`depz_check`](#depz_check).

### depz_check_report_at

```c
DEPZ_INFERENCE_API depz_status depz_check_report_at(const depz_check_report *r, size_t i, depz_check_item_t *out);
```

See [`depz_check`](#depz_check).

### depz_check_report_json

```c
DEPZ_INFERENCE_API depz_status depz_check_report_json(const depz_check_report *r, char *buf, size_t cap,
                                                      size_t *needed);
```

The whole report as JSON: {"schema": "depz.check/1", "ok" (no item failed), "versions", "host",
"device", "engines", "cameras", "model_cache", "checks": [{"id", "status": "ok" | "info" | "warn" |
"fail", "message", "fix", "code"}]} (fix and code left out when there is none). Buffer rule as
depz_last_error_details.

### depz_check_report_release

```c
DEPZ_INFERENCE_API void depz_check_report_release(depz_check_report *r);
```

See [`depz_check_report_json`](#depz_check_report_json).

## The depth stage (`depz/depth.h`)

DEPZ Camera SDK - C API, the depth module (libdepz_depth).

The depth stage: a model of inference.h run on every frame of a pipeline
(Python: DepthStage), its region of interest, and depth from disparity.
Contract rules: contracts/sdk/c_api.md.

### depz_depth_stage_create

```c
DEPZ_DEPTH_API depz_status depz_depth_stage_create(depz_inference *inf, depz_stage **out);
```

The depth stage, named "depth": runs inf on the canvas pair of every frame
and adds DEPZ_IMAGE_DISPARITY (DEPZ_IMAGE_DEPTH for a model that gives
depth), and depth and the point cloud where the calibration gives them. Its
region, disparity offset and the eye of a mono model are those of the
pipeline's config. Takes a reference to inf. A stereo model on a one-eye
source: DEPZ_E_MODEL_NEEDS_STEREO at depz_pipeline_start. Python:
DepthStage(model).

### depz_scale_point_t

```c
typedef struct {
  uint32_t struct_size;
  double x, y, distance_m;
} depz_scale_point_t;
```

A point of known distance for the depth-scale fit: x, y pixel coordinates of the last
result's depth map (DEPZ_IMAGE_DEPTH: the canvas's valid region; a point is in the pixel
floor(x + 0.5), floor(y + 0.5)) and the true distance there along the model's depth,
metres (> 0). Python: one (x, y, distance_m) of DepthStage.fit_depth_scale's points.
An input struct in an array: the caller sets every element's struct_size to the sizeof
of its own struct (the array's stride); elements of different struct_size, one too
small for distance_m or above 4096: DEPZ_E_UNSUPPORTED_VERSION.

### depz_depth_scale_t

```c
typedef struct {
  uint32_t struct_size;
  double depth_scale, depth_offset;
} depz_depth_scale_t;
```

The controls of a monocular model's depth scale (the inference's depth_scale and
depth_offset: DEPZ_SCOPE_INFERENCE) as a fit or a reset set them.

### depz_depth_stage_fit_scale

```c
DEPZ_DEPTH_API depz_status depz_depth_stage_fit_scale(depz_stage *stage, const depz_scale_point_t *pts, size_t n,
                                                      depz_depth_scale_t *out);
```

Makes a monocular model's depth metres from n known distances, on the depth map of the
stage's last result (Python: DepthStage.fit_depth_scale): a relative model
(DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE) gets depth_scale and depth_offset by least squares in
inverse depth (2 points or more at different depths), a metric one a trim of depth_scale
(1 point or more; the offset back to 0). Set as the model's controls, under its lock:
between two of its runs (the frames in flight keep the values they were submitted with).
Not recorded: a replay starts at the defaults. A pipeline running the stage reports
depz_pipeline_info_t.depth_scale_kind DEPZ_DEPTH_SCALE_USER_SCALED. \*out (may be NULL;
struct_size set by the caller): the values set. Refused, nothing changed:
DEPZ_E_INVALID_ARGUMENT with details.reason (contracts/errors.json) stereo_model (a stereo
model: its depth is metres from the calibration), too_few_points, invalid_point (a
coordinate not finite, a distance not > 0), point_outside, no_depth_at_point (the last
three with details.point: the point's index), fit_out_of_range (details depth_scale,
depth_offset); DEPZ_E_INVALID_STATE before the stage's first result; DEPZ_E_UNAVAILABLE
for a model without the two controls (an own model that declares none, or whose two are not
numbers with a default); DEPZ_E_INTERNAL when the model
refuses a value (both put back; details.controls: the ones refused). stage not a depth stage, pts NULL with
n > 0: DEPZ_E_INVALID_ARGUMENT.

### depz_depth_stage_reset_scale

```c
DEPZ_DEPTH_API depz_status depz_depth_stage_reset_scale(depz_stage *stage, depz_depth_scale_t *out);
```

The model's depth_scale / depth_offset back to their defaults (depth_scale_kind back to
metric / relative); \*out (may be NULL) the values set. A stereo model:
DEPZ_E_INVALID_ARGUMENT (details.reason stereo_model); a model without the two controls
(an own model): DEPZ_E_UNAVAILABLE; a value the model refuses: DEPZ_E_INTERNAL (both put
back). Python: DepthStage.reset_depth_scale.

### depz_pipeline_set_roi

```c
DEPZ_DEPTH_API depz_status depz_pipeline_set_roi(depz_pipeline *p, const depz_roi_t *roi);
```

The region of the depth stage while the pipeline runs (the config's roi;
clear_roi: the whole frame again). Python: DepthStage.set_region. A
running pipeline applies it on its worker between frames: the canvas and
its rectification maps are built again for it (not the model) and the
stages prepared again; every later frame's info (has_roi, roi\_\*) gives the
part of the frame its maps cover. A region that is not one of the frame
(depz_roi_t's rule, Python InferenceRoi's, with its messages:
contracts/sdk/pipeline_config_vectors.json) or whose pixels (w \* frame_width
wide, h \* the frame's height at that density high) do not fit the model
input: DEPZ_E_INVALID_ARGUMENT, and the region in force stays. A pipeline that does not run keeps the region for
depz_pipeline_start, which checks it. roi NULL: DEPZ_E_INVALID_ARGUMENT.

### depz_pipeline_clear_roi

```c
DEPZ_DEPTH_API depz_status depz_pipeline_clear_roi(depz_pipeline *p);
```

See [`depz_pipeline_set_roi`](#depz_pipeline_set_roi).

## The region plan (`depz/depth.h`)

### depz_region_status

```c
typedef int32_t depz_region_status;
```

What a region plan made of the rectangle (Python: RegionStatus). FROZEN ids,
written between the markers from contracts/region/region_status.json. Every
status but DEPZ_REGION_SUPPORTED means the whole frame. 1 is retired
(refused_wide_angle, last produced by 0.3.4: a wide-angle calibration's
region is a part of its view window since 0.4.0) and never reused.

### depz_region_status_code

```c
enum depz_region_status_code {
  /* BEGIN region_status.json */
  DEPZ_REGION_SUPPORTED = 0,
  DEPZ_REGION_NO_SMALLER_SIZE = 2,
  DEPZ_REGION_NO_INPUT_SIZE = 3
  /* END region_status.json */
};
```

See [`depz_region_status`](#depz_region_status).

### depz_region_query_t

```c
typedef struct {
  uint32_t struct_size;
  const char *model;               /* models.json slug */
  const char *variant;
  const char *engine;              /* NULL: the engine depz_inference_create would take */
  int32_t eye_width, eye_height;   /* one eye, px: only its aspect ratio matters */
  int32_t has_rect;                /* 0 (default): the whole frame */
  double x, y, w, h;               /* the rectangle, fractions of the rectified frame */
  int32_t full_width, full_height; /* the whole frame's model input (the region's density);
                                      0, 0 (default): the whole frame's own. Every calibration
                                      shows a region (a wide-angle one: a part of its view
                                      window) */
} depz_region_query_t;
```

What depz_plan_region plans (Python: plan_region's arguments). Start from
depz_region_query_init; a field beyond struct_size keeps its default.

### depz_region_query_init

```c
static inline void depz_region_query_init(depz_region_query_t *q) {
  memset(q, 0, sizeof *q);
  q->struct_size = (uint32_t)sizeof *q;
}
```

See [`depz_region_query_t`](#depz_region_query_t).

### depz_region_plan_t

```c
typedef struct {
  uint32_t struct_size;
  depz_region_status status;
  int32_t has_region;              /* 0: the whole frame */
  double region_x, region_y, region_w, region_h;  /* depz_roi_t's fields, when has_region */
  int32_t region_frame_width;
  int32_t has_input;               /* 0: the variant's own size */
  int32_t input_width, input_height;
} depz_region_plan_t;
```

The plan (Python: RegionPlan). Build the model at the input (depz_inference_create
in_w, in_h; has_input 0: the variant's own size) and, when has_region, pass the region
(a depz_roi_t of region_x/y/w/h, region_frame_width) as depz_pipeline_config_t.roi.

### depz_plan_region

```c
DEPZ_DEPTH_API depz_status depz_plan_region(depz_context *ctx, const depz_region_query_t *q,
                                            depz_region_plan_t *out);
```

The model input and the region that run model on a rectangle of the frame,
or on the whole frame (has_rect 0: a portrait eye's portrait input). Pure: no
download, no pipeline. An unknown model or variant: DEPZ_E_NOT_FOUND; a bad
eye size, rectangle or full size: DEPZ_E_INVALID_ARGUMENT. A refusal is a
status, never an error. Python: plan_region.

### depz_pipeline_disparity_to_depth

```c
DEPZ_DEPTH_API depz_status depz_pipeline_disparity_to_depth(depz_pipeline *p, const depz_image_t *disparity,
                                                            float *out, int32_t out_stride_bytes);
```

Depth (metres, 0 where none) from a disparity image of this pipeline's
canvas, as the pipeline computes it. out: F32, the size of disparity,
caller-owned; out_stride_bytes its row stride. A mono pipeline:
DEPZ_E_UNAVAILABLE.

## The standard filters (`depz/depth.h`)

### depz_filter

```c
typedef struct depz_filter depz_filter;
```

One of the standard filters, by slug (the chain a depth stage runs; its
filters' controls: DEPZ_SCOPE_FILTER, Python "filter:&lt;slug>"). It works on the map of
its domain, in place; a dropped value becomes 0 (a point: 0, 0, 0). Not
thread-safe: one thread at a time per filter.

### depz_filter_domain

```c
typedef int32_t depz_filter_domain;
enum {
  DEPZ_FILTER_DISPARITY = 0,   /* h x w float32 disparities (px), before depth */
  DEPZ_FILTER_DEPTH = 1,       /* h x w float32 depths (m) */
  DEPZ_FILTER_POINT_CLOUD = 2  /* h x w x 3 float32 points (m), organized */
};
```

### depz_filter_create

```c
DEPZ_DEPTH_API depz_status depz_filter_create(depz_context *ctx, const char *slug, depz_filter **out);
```

The filter of this slug, its controls at their defaults (enabled false):
"reliability", "speckle", "zclip", "edge", "temporal_ema", "bbox",
"stat_outlier"; another slug: DEPZ_E_NOT_FOUND {"filter": slug}. A
standalone filter has its own controls: depz_filter_controls_count / \_at, depz_filter_control_get /
\_set_number below. The filters of a pipeline's depth stage are other
objects: their controls are DEPZ_SCOPE_FILTER with the filter's slug
(depz_control\_\*, depz.h), coerced the same way.

### depz_filter_release

```c
DEPZ_DEPTH_API void depz_filter_release(depz_filter *f);
```

See [`depz_filter_create`](#depz_filter_create).

### depz_filter_slugs

```c
DEPZ_DEPTH_API depz_status depz_filter_slugs(char *buf, size_t cap, size_t *needed);
```

The slugs of the standard chain in its order, a JSON array (buffer rule of
depz_last_error_details).

### depz_filter_info

```c
DEPZ_DEPTH_API depz_status depz_filter_info(const depz_filter *f, char *buf, size_t cap, size_t *needed);
```

{"slug", "label", "operates_on" ("disparity", "depth", "point_cloud"),
"controls": [{"name", "type", "label", "unit", "min", "max", "step",
"default", "value"}]} (buffer rule of depz_last_error_details).

### depz_filter_domain_of

```c
DEPZ_DEPTH_API depz_status depz_filter_domain_of(const depz_filter *f, depz_filter_domain *out);
```

See [`depz_filter_info`](#depz_filter_info).

### depz_filter_context_t

```c
typedef struct {
  uint32_t struct_size;
  int32_t left_room_px;
  double disparity_floor_px;
  double disparity_ceiling_px;
} depz_filter_context_t;
```

What the maps are (Python: FilterContext): the columns of scene the model
saw left of the map's first column, and the range of disparities it can
give (ceiling NaN: none). NULL: FilterContext() - no room, floor 0, no
ceiling; a field beyond struct_size: its value there.

### depz_filter_set_context

```c
DEPZ_DEPTH_API depz_status depz_filter_set_context(depz_filter *f, const depz_filter_context_t *context);
```

See [`depz_filter_context_t`](#depz_filter_context_t).

### depz_filter_apply

```c
DEPZ_DEPTH_API depz_status depz_filter_apply(depz_filter *f, float *data, int32_t width, int32_t height,
                                             int64_t stride_bytes);
```

Runs the filter on data in place: height rows of width values (the point
cloud: width points of 3 floats), stride_bytes apart. A disabled filter
leaves data as it is.

### depz_filter_reset

```c
DEPZ_DEPTH_API depz_status depz_filter_reset(depz_filter *f);
```

Forgets what the filter keeps between frames (a new scene, a new size).

### depz_filter_controls_count

```c
DEPZ_DEPTH_API depz_status depz_filter_controls_count(const depz_filter *f, int32_t *count);
```

A standalone filter's controls (Python: Filter.controls, control_get,
control_set): the same rows and the same coercion as DEPZ_SCOPE_FILTER of a
depth stage (one code path: clamped, snapped, an int rounded, then the
filter's own rules, such as zclip's max kept above min). out: the struct of
depz_controls_at (struct_size set by the caller), its value the one in
force. An index outside [0, count): DEPZ_E_INVALID_ARGUMENT. An unknown name:
DEPZ_E_NOT_FOUND {"control": name, ...}. A bool is set as a
number (nonzero: true); there are no text controls. A value the coercion
refuses (NaN to an int): DEPZ_E_INVALID_ARGUMENT, the value in force kept.
depz_filter_control_get gives the value stored after a set.

### depz_filter_controls_at

```c
DEPZ_DEPTH_API depz_status depz_filter_controls_at(const depz_filter *f, int32_t i, depz_control_t *out);
```

See [`depz_filter_controls_count`](#depz_filter_controls_count).

### depz_filter_control_get

```c
DEPZ_DEPTH_API depz_status depz_filter_control_get(const depz_filter *f, const char *name, depz_control_t *out);
```

See [`depz_filter_controls_count`](#depz_filter_controls_count).

### depz_filter_control_set_number

```c
DEPZ_DEPTH_API depz_status depz_filter_control_set_number(depz_filter *f, const char *name, double value);
```

See [`depz_filter_controls_count`](#depz_filter_controls_count).

### depz_pipeline_filter_reset

```c
DEPZ_DEPTH_API depz_status depz_pipeline_filter_reset(depz_pipeline *p, const char *slug);
```

Resets one filter of the pipeline's depth stage (the reference: a stage filter's
reset()): asked here, done by the pipeline's worker between two frames, so
the next frame after the call sees a reset filter. Returns once asked (no
wait). An unknown slug or a pipeline without a depth stage: DEPZ_E_NOT_FOUND
{"filter": slug}.

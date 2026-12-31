// Copyright 2026 DEPZ
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// The arithmetic of SLAM's poses in ROS's axes: x forward, y left, z up (REP 103), and the frames
// map -> odom -> base (REP 105).
#pragma once

#include <tf2/LinearMath/Matrix3x3.h>
#include <tf2/LinearMath/Transform.h>
#include <tf2/LinearMath/Vector3.h>

#include <geometry_msgs/msg/pose.hpp>
#include <geometry_msgs/msg/transform.hpp>
#include <geometry_msgs/msg/twist.hpp>

namespace depz_ros2
{

// The left eye's optical frame in the camera's link: no way between them, z of the eye forward.
inline tf2::Transform optical_in_link()
{
  return tf2::Transform(tf2::Matrix3x3(0, 0, 1, -1, 0, 0, 0, -1, 0), tf2::Vector3(0, 0, 0));
}

// SLAM's pose (camera_from_world, 16 numbers row by row, the axes of the first frame's left eye) as
// the place of the robot's base in the base's own axes at the start. eye: the left eye in the base.
inline tf2::Transform base_in_start(const double * p, const tf2::Transform & eye)
{
  const tf2::Transform camera_from_world(
    tf2::Matrix3x3(p[0], p[1], p[2], p[4], p[5], p[6], p[8], p[9], p[10]),
    tf2::Vector3(p[3], p[7], p[11]));
  return eye * camera_from_world.inverse() * eye.inverse();
}

inline geometry_msgs::msg::Transform transform_message(const tf2::Transform & t)
{
  geometry_msgs::msg::Transform m;
  const tf2::Quaternion q = t.getRotation().normalized();
  m.translation.x = t.getOrigin().x();
  m.translation.y = t.getOrigin().y();
  m.translation.z = t.getOrigin().z();
  m.rotation.x = q.x();
  m.rotation.y = q.y();
  m.rotation.z = q.z();
  m.rotation.w = q.w();
  return m;
}

inline geometry_msgs::msg::Pose pose_message(const tf2::Transform & t)
{
  const geometry_msgs::msg::Transform m = transform_message(t);
  geometry_msgs::msg::Pose pose;
  pose.position.x = m.translation.x;
  pose.position.y = m.translation.y;
  pose.position.z = m.translation.z;
  pose.orientation = m.rotation;
  return pose;
}

// The speed between two places, in the axes of the first of them (nav_msgs/Odometry: the child's).
inline geometry_msgs::msg::Twist speed_between(
  const tf2::Transform & before, const tf2::Transform & now, double seconds)
{
  const tf2::Transform step = before.inverse() * now;
  const tf2::Quaternion q = step.getRotation().normalized();
  const tf2::Vector3 way = step.getOrigin() / seconds;
  tf2::Vector3 turn(0, 0, 0);
  const double angle = q.getAngleShortestPath();
  if (angle > 1e-9) {  // the axis of the shorter way round
    turn = q.getAxis() * ((q.w() < 0 ? -angle : angle) / seconds);
  }
  geometry_msgs::msg::Twist m;
  m.linear.x = way.x();
  m.linear.y = way.y();
  m.linear.z = way.z();
  m.angular.x = turn.x();
  m.angular.y = turn.y();
  m.angular.z = turn.z();
  return m;
}

}  // namespace depz_ros2

"""基础世界死亡生命周期的 C ABI；状态由 C 世界持有。"""
import ctypes as C

from rw_combat import DamageFactors, DamageResult, HealthState, load as load_combat
from rw_world import CollisionState, UnitState
from rw_terrain import FormationState, MoveStatus, UnitPathState

KEEP_WRECK, CLEAR_COLLIDABLE, BUILDING = 1, 2, 4
CLEAR_CARGO, KILL_CARGO, DEFER_CARGO = 8, 16, 32
IGNORE_HEALTH = 64
DESTROYED, ATTACHMENT_REMOVED, NEW_MESSAGE = 1, 2, 3
TRANSPORT_UNLOADED_OR_REMOVED, LEFT_TRANSPORT = 4, 5
TRANSPORTING_NEW_UNIT, ENTERED_TRANSPORT, TEAM_CHANGED, KILLED_UNIT = 6, 7, 8, 9
TRANSPORT_COUNT_UNITS, TRANSPORT_UNLOADING, TRANSPORT_ALLOW_NEUTRAL = 1, 2, 4
TRANSPORT_BLOCK_AIR_WATER, TRANSPORT_BLOCK_CARRIERS, TRANSPORT_CANNOT_BE_LOADED = 8, 16, 32
TRANSPORT_ADOPT_TEAM, TRANSPORT_NEUTRAL_WHEN_EMPTY, TRANSPORT_KEEP_CARGO_TEAM = 64, 128, 256
ADD_ENERGY = 1
MESSAGE_NONE, MESSAGE_SELF, MESSAGE_EVENT_SOURCE = 0, 1, 2


class LifecycleState(C.Structure):
    _fields_ = [("death_ms", C.c_int64)] + [(name, C.c_uint32) for name in
                 ("listed", "present", "removed", "team_registered")]


class ObjectState(C.Structure):
    _fields_ = [("unit", UnitState), ("collision", CollisionState), ("health", HealthState),
                ("lifecycle", LifecycleState), ("formation", FormationState),
                ("move", MoveStatus), ("path", UnitPathState)]


# C 世界只在同步清舱期间调用；调用方必须保持 callback 对象存活到清除条件为止。
CargoCondition = C.CFUNCTYPE(C.c_int32, C.c_void_p, C.POINTER(ObjectState))


class NullableCargoCondition:
    """允许用 None 传入 C 的空函数指针，同时拒绝整数或错误地址。"""

    @classmethod
    def from_param(cls, value):
        if value is None:
            return CargoCondition()
        return CargoCondition.from_param(value)


class TeamUnitCounts(C.Structure):
    _fields_ = [(name, C.c_int32) for name in ("total", "completed", "incomplete")]


class AttachmentState(C.Structure):
    _fields_ = [("parent_id", C.c_uint32), ("slot", C.c_int32), ("attached_ms", C.c_int32),
                ("slot_count", C.c_uint32), ("stored_slot_count", C.c_uint32),
                ("parent_heading", C.c_float), ("collidable_on_detach", C.c_uint32)]


class AttachmentSlot(C.Structure):
    _fields_ = [("unit_id", C.c_uint32), ("keep_alive_when_parent_dies", C.c_uint32)]


class AttachmentTransform(C.Structure):
    """挂载槽的空间偏移、混合时限与朝向策略。"""
    _fields_ = [(name, C.c_float) for name in
                ("x", "y", "height", "blend_duration_ms", "idle_dir", "idle_dir_reversing")] + [
                ("rotate_with_parent", C.c_uint32), ("lock_rotation", C.c_uint32)]


ONLY_PARENT_TARGET, INHERIT_TARGET_IF_EMPTY = 1, 2


class DeathFallState(C.Structure):
    """死亡坠落快照；高度独立存储，跨帧标志由 C 世界推进。"""
    _fields_ = [(name, C.c_float) for name in ("velocity", "acceleration", "movement_lock")] + [
        (name, C.c_uint32) for name in ("keep_wreck", "landed", "finished")]


class TransportRules(C.Structure):
    """已解析的运输规则，标签缓冲区依次存放自身和接收标签。"""
    _fields_ = [("capacity", C.c_int32), ("slots_needed", C.c_int32)] + [
        (name, C.c_uint32) for name in ("flags", "movement_mask", "tag_count", "accepted_tag_count")]


def set_transport_rules(lib, world, identity, rules, tags=None):
    """在 ctypes 将数组转换为裸指针前，核对两段标签共用的 c_uint32 数组长度。"""
    if rules.tag_count + rules.accepted_tag_count > (len(tags) if tags is not None else 0):
        raise ValueError("Incomplete transport tag buffer")
    return lib.rw_world_set_transport_rules(world, identity, C.byref(rules), tags)


class UnloadRules(C.Structure):
    """显式卸载规则。传零距离不驶离，未调用 setter 时世界默认角度 180、距离 70。"""
    _fields_ = [(name, C.c_float) for name in ("offset_x", "offset_y", "angle", "height_offset")] + [
        ("keep_height", C.c_uint32), ("move_distance", C.c_float), ("keep_orders", C.c_uint32)]


class UnloadState(C.Structure):
    """待避碰的载具和剩余时间。当前排除对象见 UnitState.excluded_id。"""
    _fields_ = [("carrier_id", C.c_uint32), ("remaining", C.c_float)]


class EventListener(C.Structure):
    _fields_ = [(name, C.c_uint32) for name in ("event", "action_flags", "recursion_limit", "message_target")] + [("energy_add", C.c_float)]


class EventState(C.Structure):
    _fields_ = [("type_id", C.c_uint32), ("energy", C.c_float), ("listener_count", C.c_uint32)]


class QueuedEvent(C.Structure):
    _fields_ = [(name, C.c_uint32) for name in ("receiver_id", "source_id", "type_id", "listener_index")] + [("listener", EventListener)]


def load(path):
    lib = load_combat(path)
    for name, layout in (("rw_lifecycle_state_size", LifecycleState), ("rw_object_state_size", ObjectState),
                         ("rw_attachment_state_size", AttachmentState), ("rw_event_state_size", EventState),
                         ("rw_attachment_transform_size", AttachmentTransform),
                         ("rw_death_fall_state_size", DeathFallState),
                         ("rw_transport_rules_size", TransportRules),
                         ("rw_unload_rules_size", UnloadRules), ("rw_unload_state_size", UnloadState),
                         ("rw_event_listener_size", EventListener), ("rw_queued_event_size", QueuedEvent)):
        function = getattr(lib, name)
        function.argtypes, function.restype = [], C.c_uint32
        if function() != C.sizeof(layout):
            raise RuntimeError(f"Incompatible lifecycle ABI: {name}")
    for name, parameters in {
        "enable_lifecycle": [C.c_uint32, C.c_uint32, C.c_uint32],
        "get_object": [C.c_uint32, C.POINTER(ObjectState)],
        "object_count": [],
        "object_id_at": [C.c_uint32, C.POINTER(C.c_uint32)],
        "team_unit_counts": [C.c_int32, C.POINTER(TeamUnitCounts)],
        "kill": [C.c_uint32],
        "check_death": [C.c_uint32],
        "damage": [C.c_uint32, C.c_float, C.POINTER(DamageFactors), C.c_uint32, C.POINTER(DamageResult)],
        "remove_wreck": [C.c_uint32],
        "remove_object": [C.c_uint32],
        "configure_attachments": [C.c_uint32, C.POINTER(C.c_uint32), C.c_uint32, C.c_uint32],
        "attach": [C.c_uint32, C.c_uint32, C.c_uint32],
        "detach": [C.c_uint32],
        "get_attachments": [C.c_uint32, C.POINTER(AttachmentState), C.POINTER(AttachmentSlot), C.c_uint32],
        "set_attachment_transforms": [C.c_uint32, C.POINTER(AttachmentTransform), C.c_uint32],
        "set_attachment_targets": [C.c_uint32, C.POINTER(C.c_uint32), C.c_uint32],
        "update_attachments": [C.c_uint32],
        "set_height": [C.c_uint32, C.c_float],
        "get_height": [C.c_uint32, C.POINTER(C.c_float)],
        "set_death_fall": [C.c_uint32, C.POINTER(DeathFallState)],
        "get_death_fall": [C.c_uint32, C.POINTER(DeathFallState)],
        "set_transport_parent": [C.c_uint32, C.c_uint32],
        "get_transport_parent": [C.c_uint32, C.POINTER(C.c_uint32)],
        "set_cargo": [C.c_uint32, C.POINTER(C.c_uint32), C.c_uint32],
        "get_cargo": [C.c_uint32, C.POINTER(C.c_uint32), C.POINTER(C.c_uint32), C.c_uint32],
        "set_transport_rules": [C.c_uint32, C.POINTER(TransportRules), C.POINTER(C.c_uint32)],
        "cargo_slots_used": [C.c_uint32, C.POINTER(C.c_int32)],
        "can_load_cargo": [C.c_uint32, C.c_uint32, C.c_uint32, C.POINTER(C.c_uint32)],
        "try_load_cargo": [C.c_uint32, C.c_uint32, C.c_uint32, C.POINTER(C.c_uint32)],
        "load_cargo_unchecked": [C.c_uint32, C.c_uint32],
        "remove_cargo": [C.c_uint32, C.c_uint32],
        "set_unload_rules": [C.c_uint32, C.POINTER(UnloadRules)],
        "get_unload_state": [C.c_uint32, C.POINTER(UnloadState)],
        "unload_cargo": [C.c_uint32, C.c_uint32, C.c_uint32, C.c_uint32, C.POINTER(C.c_uint32)],
        "unload_last_cargo": [C.c_uint32, C.c_uint32, C.POINTER(C.c_uint32)],
        "clear_cargo": [C.c_uint32, C.c_uint32],
        "set_cargo_condition": [C.c_uint32, NullableCargoCondition, C.c_void_p],
        "set_attachment_cargo": [C.c_uint32, C.POINTER(C.c_uint32), C.c_uint32],
        "set_attachment_build": [C.c_uint32, C.POINTER(C.c_uint32), C.c_uint32],
        "set_attachment_keep_team": [C.c_uint32, C.POINTER(C.c_uint32), C.c_uint32],
        "set_attachment_unload_position": [C.c_uint32, C.POINTER(C.c_uint32), C.c_uint32],
        "attach_created": [C.c_uint32, C.POINTER(C.c_uint32), C.c_uint32],
        "set_build_progress": [C.c_uint32, C.c_float],
        "set_paid_build_progress": [C.c_uint32, C.c_float],
        "get_paid_build_progress": [C.c_uint32, C.POINTER(C.c_float)],
        "set_events": [C.c_uint32, C.POINTER(EventState), C.POINTER(EventListener)],
        "get_events": [C.c_uint32, C.POINTER(EventState), C.POINTER(EventListener), C.c_uint32],
        "event_count": [],
        "event_at": [C.c_uint32, C.POINTER(QueuedEvent)],
        "emit_event": [C.c_uint32, C.c_uint32, C.c_uint32],
        "process_events": [],
    }.items():
        function = getattr(lib, "rw_world_" + name)
        function.argtypes = [C.c_void_p, *parameters]
        function.restype = C.c_uint32 if name in ("object_count", "event_count") else C.c_int32
    return lib

#[path = "../../bindings/rust/rw_engine.rs"]
mod rw_engine;
use rw_engine::*;

fn main() {
    // 指针仅在同步调用期间借出；调用前核对 ABI 布局与浮点环境。
    unsafe {
        assert_eq!(1, rw_abi_version());
        assert_eq!(std::mem::size_of::<Motion>() as u32, rw_motion_size());
        assert_eq!(std::mem::size_of::<Body>() as u32, rw_body_size());
        assert_eq!(0, rw_check_float_environment());
        let mut motion = Motion { speed: 2.0, y_scale: 1.0, throttle: 1.0, heading: 45.0, ..Default::default() };
        assert_eq!(0, rw_motion_step(&mut motion, 1.0));
        let mut a = Body { x: motion.x, y: motion.y, radius: 10.0, mass: 3000.0,
            id: 1, layer: 1, mobile: 1, orderable: 1, ..Default::default() };
        let mut b = Body { x: 12.0, radius: 10.0, mass: 3000.0, id: 2,
            layer: 1, mobile: 1, orderable: 1, ..Default::default() };
        assert_eq!(1, rw_collision_pair(&mut a, &mut b, 1.0, 42));
        println!("{:08x} {:08x} {:08x} {:08x} {:08x} {:08x}",
            motion.x.to_bits(), motion.y.to_bits(), a.push_x.to_bits(),
            a.push_y.to_bits(), b.push_x.to_bits(), b.push_y.to_bits());
    }
}

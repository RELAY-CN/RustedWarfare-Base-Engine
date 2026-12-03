#[path = "../../bindings/rust/rw_combat.rs"]
mod rw_combat;
use rw_combat::*;

fn dump(s: &HealthState, result: Option<&DamageResult>) {
    let mut words = vec![s.health.to_bits(), s.max_health.to_bits(), s.shield.to_bits(),
        s.max_shield.to_bits(), s.shield_hit.to_bits(), s.shield_disabled.to_bits(),
        s.health_delta.to_bits(), s.build_progress.to_bits(), s.last_damage_ms as u32,
        s.last_attacker_id, s.dead];
    if let Some(r) = result { words.extend([r.remaining.to_bits(), r.death_requested]); }
    println!("{}", words.iter().map(|v| format!("{v:08x}")).collect::<Vec<_>>().join(" "));
}

fn main() {
    unsafe {
        assert_eq!(size_of::<HealthState>(), rw_health_state_size() as usize);
        assert_eq!(size_of::<DamageFactors>(), rw_damage_factors_size() as usize);
        assert_eq!(size_of::<DamageResult>(), rw_damage_result_size() as usize);
        let mut state = HealthState { health: 100., max_health: 100., shield: 10., max_shield: 10.,
            build_progress: 1., ..Default::default() };
        let mut result = DamageResult::default();
        let mut factors = DamageFactors { shield: 2., shield_absorption: 0.5, health: 3. };
        assert_eq!(0, rw_health_damage(&mut state, 6., &factors, 7, 42, &mut result));
        dump(&state, Some(&result));
        factors.shield_absorption = 0.25;
        assert_eq!(0, rw_health_repair(&mut state, 10., &factors));
        dump(&state, None);
        assert_eq!(0, rw_health_damage(&mut state, 150., std::ptr::null(), 0, 43, &mut result));
        dump(&state, Some(&result));
    }
}

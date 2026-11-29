const alpha_cu = 0.00393;
const T_ref = 20.0;
const R_ref = 1.20;
const V_nom = 12.0;

function getBatR(T) {
  const T_k = T + 273.15;
  const T_ref_k = 25.0 + 273.15;
  const B = 2200;
  return 0.052 * Math.exp(B * (1/T_k - 1/T_ref_k));
}

function getGearEta(T) {
  if (T >= 35) return 0.76;
  if (T <= -20) return 0.48;
  return 0.48 + (0.76 - 0.48) * (T + 20) / 55;
}

let maxP = 0, bestT_P = 0;
let maxTau = 0, bestT_Tau = 0;
let maxElec = 0, bestT_Elec = 0;

console.log('T(°C)\tR_bat(mΩ)\tR_coil(Ω)\tI_surge(A)\tV_term(V)\tP_elec(W)\tTorque(kg-cm)\tP_wheel(W)');

for (let T = 0; T <= 50; T += 1) {
  const R_coil = R_ref * (1 + alpha_cu * (T - T_ref));
  const R_eq = R_coil / 4;
  const R_bat = getBatR(T);
  const R_wire = 0.025;
  const R_bts = 0.008 * (1 + 0.005 * (T - T_ref));
  const R_sys = R_eq + R_bat + R_wire + R_bts;

  const I_surge = V_nom / R_sys;
  const V_term = V_nom - I_surge * R_bat;
  const P_elec = V_term * I_surge;

  const B_mag = 1.0 - 0.0015 * (T - T_ref);
  const Kt = (1.22 / 10.0) * B_mag;
  const tau_total = 4 * Kt * (I_surge / 4);
  const tau_kgcm = tau_total * 10.197;

  const i_no_load = 0.70 + Math.max(0, (25 - T) * 0.015);
  const RPM_nl = (600 * (V_term / 12.0) / B_mag) * (1 - (i_no_load * R_coil) / V_term);
  const omega_nl = Math.max(0, RPM_nl * (2 * Math.PI / 60));
  const eta = getGearEta(T);
  const P_wheel_peak = 0.25 * tau_total * omega_nl * eta;

  if (P_wheel_peak > maxP) { maxP = P_wheel_peak; bestT_P = T; }
  if (tau_kgcm > maxTau) { maxTau = tau_kgcm; bestT_Tau = T; }
  if (P_elec > maxElec) { maxElec = P_elec; bestT_Elec = T; }

  if (T % 5 === 0) {
    console.log([
      T,
      (R_bat * 1000).toFixed(1),
      R_coil.toFixed(3),
      I_surge.toFixed(1),
      V_term.toFixed(2),
      P_elec.toFixed(1),
      tau_kgcm.toFixed(1),
      P_wheel_peak.toFixed(1)
    ].join('\t'));
  }
}

console.log('\n--- SWEET SPOT OPTIMIZATION ---');
console.log(`Peak Wheel Mechanical Power : ${maxP.toFixed(2)} W at ${bestT_P}°C`);
console.log(`Peak Breakaway Launch Torque: ${maxTau.toFixed(2)} kg-cm at ${bestT_Tau}°C`);
console.log(`Peak Electrical Power Input : ${maxElec.toFixed(2)} W at ${bestT_Elec}°C`);


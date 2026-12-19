"""BD34353 line-out DAC board for MINUET DAP PICO: the circuit, as data.

Every part is listed with its symbol, footprint and the net of each pin.
gen_schematic.py and gen_pcb.py read this file; edit the circuit here and
run both again.
"""

# ---------------------------------------------------------------- helpers
PARTS = []      # dicts: ref, lib, sym, value, fp, nets{pin: net}, group, units, extra
NC = None       # pin left open (a no-connect flag is drawn)


def part(ref, sym, value, fp, nets, group, units=None, dnp=False, note=''):
    lib, name = sym.split(':')
    PARTS.append(dict(ref=ref, lib=lib, sym=name, value=value, fp=fp,
                      nets={str(k): v for k, v in nets.items()}, group=group,
                      units=units, dnp=dnp, note=note))


R0603 = 'Resistor_SMD:R_0603_1608Metric'
R0402 = 'Resistor_SMD:R_0402_1005Metric'
C0402 = 'Capacitor_SMD:C_0402_1005Metric'
C0603 = 'Capacitor_SMD:C_0603_1608Metric'
C0805 = 'Capacitor_SMD:C_0805_2012Metric'
C1206 = 'Capacitor_SMD:C_1206_3216Metric'
CPOLY = 'Capacitor_Tantalum_SMD:CP_EIA-3528-21_Kemet-B'
FB0805 = 'Inductor_SMD:L_0805_2012Metric'
SOT23 = 'Package_TO_SOT_SMD:SOT-23'
SOT235 = 'Package_TO_SOT_SMD:SOT-23-5'
MSOP12 = 'Package_SO:MSOP-12-1EP_3x4mm_P0.65mm_EP1.65x2.85mm'
SOIC8 = 'Package_SO:SOIC-8_3.9x4.9mm_P1.27mm'

_n = {}


def nxt(prefix):
    _n[prefix] = _n.get(prefix, 0) + 1
    return f'{prefix}{_n[prefix]}'


def R(a, b, value, group, fp=R0603, dnp=False):
    ref = nxt('R')
    part(ref, 'Device:R', value, fp, {1: a, 2: b}, group, dnp=dnp)
    return ref


def C(a, b, value, group, fp=C0402, pol=False):
    ref = nxt('C')
    part(ref, 'Device:C_Polarized' if pol else 'Device:C', value, fp, {1: a, 2: b}, group)
    return ref


def FB(a, b, value, group):
    ref = nxt('FB')
    part(ref, 'Device:FerriteBead_Small', value, FB0805, {1: a, 2: b}, group)
    return ref


# ---------------------------------------------------------------- J1: DAP connector
# MINUET DAP PICO J4 (on the DAP's bottom side). Pin 1 at (104.77, 68.37) with the
# board origin at (100, 60), as in the MINUET .kicad_pcb.
j1 = {i: NC for i in range(1, 41)}
j1.update({2: 'SYS_SW', 4: 'SYS_SW', 3: 'I2C_SDA', 5: 'I2C_SCL', 7: 'MCLK_IN',
           12: 'BCK_IN', 35: 'LRCK_IN', 40: 'DATA_IN', 32: 'DAC_MUTE'})
for g in (6, 9, 14, 20, 25, 30, 34, 39):
    j1[g] = 'GND'
part('J1', 'Connector_Generic:Conn_02x20_Odd_Even', 'DAP (MINUET J4)',
     'Connector_PinSocket_2.54mm:PinSocket_2x20_P2.54mm_Vertical', j1, 'conn')

for i in (1, 2, 3):
    part(f'H{i}', 'Mechanical:MountingHole', 'M2.5', 'MountingHole:MountingHole_2.7mm_M2.5', {}, 'mech')

# ---------------------------------------------------------------- power
# TPS65131 module (always on: EN is not wired on the module). About +-12.1 V.
part('U1', 'bd34353_dac:TPS65131_Module', 'TPS65131 module (+-12.1V)', 'bd34353_dac:TPS65131_Module',
     {1: 'SYS_SW', 2: NC, 3: 'GND', 4: '+12V', 5: '+12V', 6: 'GND', 7: 'GND', 8: '-12V', 9: '-12V'}, 'pwr_in')
C('SYS_SW', 'GND', '22u 10V', 'pwr_in', C1206)
C('+12V', 'GND', '10u 25V', 'pwr_in', C1206)
C('-12V', 'GND', '10u 25V', 'pwr_in', C1206)

# Digital rails: DVDDIO first, then DVDD (LDO chain), AVCC last (EN/UV delay below).
FB('SYS_SW', 'SYS_SW_D', 'BLM21PG221SN1D', 'pwr_dig')
C('SYS_SW_D', 'GND', '4.7u', 'pwr_dig', C0805)
part('U2', 'Regulator_Linear:LP5907MFX-3.3', 'LP5907MFX-3.3', SOT235,
     {1: 'SYS_SW_D', 2: 'GND', 3: 'SYS_SW_D', 4: NC, 5: '+3V3'}, 'pwr_dig')
C('+3V3', 'GND', '4.7u', 'pwr_dig', C0805)
for ref, net in (('U3', 'DVDD1'), ('U4', 'DVDD2')):
    C('+3V3', 'GND', '1u', 'pwr_dig')
    part(ref, 'Regulator_Linear:LP5907MFX-1.5', 'LP5907MFX-1.5', SOT235,
         {1: '+3V3', 2: 'GND', 3: '+3V3', 4: NC, 5: net}, 'pwr_dig')
    C(net, 'GND', '4.7u', 'pwr_dig', C0805)

# +-11 V for the op amps (Vout = 100 uA x RSET)
C('+12V', 'GND', '4.7u 25V', 'pwr_ana', C0805)
part('U5', 'Regulator_Linear:LT3045xMSE', 'LT3045EMSE', MSOP12,
     {1: '+12V', 2: '+12V', 3: '+12V', 4: '+12V', 5: NC, 6: 'GND', 7: '+12V', 8: 'SET_P11',
      9: 'GND', 10: '+11V', 11: '+11V', 12: '+11V', 13: 'GND'}, 'pwr_ana')
R('SET_P11', 'GND', '110k 0.1%', 'pwr_ana')
C('SET_P11', 'GND', '4.7u', 'pwr_ana', C0805)
C('+11V', 'GND', '10u 25V', 'pwr_ana', C1206)

C('-12V', 'GND', '4.7u 25V', 'pwr_ana', C0805)
# LT3094: the exposed pad (13) is IN (-12 V), not GND.
part('U6', 'Regulator_Linear:LT3094xMSE', 'LT3094EMSE', MSOP12,
     {1: '-12V', 2: '-12V', 3: '-12V', 4: NC, 5: '-12V', 6: 'GND', 7: NC, 8: 'SET_N11',
      9: 'GND', 10: '-11V', 11: '-11V', 12: '-11V', 13: '-12V'}, 'pwr_ana')
R('SET_N11', 'GND', '110k 0.1%', 'pwr_ana')
C('SET_N11', 'GND', '4.7u', 'pwr_ana', C0805)
C('-11V', 'GND', '10u 25V', 'pwr_ana', C1206)

# 5 V for the DAC: L, R and the reference (pin 37), each from its own LT3045.
# EN/UV comes from +3V3 through 100k/100k + 1 uF: AVCC rises about 70 ms after DVDD.
R('+3V3', 'AVCC_EN', '100k', 'pwr_ana')
R('AVCC_EN', 'GND', '100k', 'pwr_ana')
C('AVCC_EN', 'GND', '1u', 'pwr_ana')
for ref, out, sn in (('U7', '+5V_L', 'SET_5L'), ('U8', '+5V_R', 'SET_5R'), ('U9', '+5V_REF', 'SET_5REF')):
    C('+11V', 'GND', '4.7u 25V', 'pwr_ana', C0805)
    part(ref, 'Regulator_Linear:LT3045xMSE', 'LT3045EMSE', MSOP12,
         {1: '+11V', 2: '+11V', 3: '+11V', 4: 'AVCC_EN', 5: NC, 6: 'GND', 7: '+11V', 8: sn,
          9: 'GND', 10: out, 11: out, 12: out, 13: 'GND'}, 'pwr_ana')
    R(sn, 'GND', '49.9k 0.1%', 'pwr_ana')
    C(sn, 'GND', '4.7u', 'pwr_ana', C0805)
    C(out, 'GND', '10u', 'pwr_ana', C0805)

# ---------------------------------------------------------------- DAC
bd = {
    1: 'GND', 2: 'I2C_SDA', 3: 'I2C_SCL', 4: 'GND', 5: 'GND', 6: 'DVDD1', 7: NC, 8: 'GND',
    9: NC, 10: '+3V3', 11: 'BCK', 12: 'LRCK', 13: 'DATA', 14: 'GND', 15: NC, 16: 'DVDD1',
    17: NC, 18: NC, 19: NC, 20: NC, 21: 'GND', 22: '+5V_R', 23: '+5V_R', 24: 'GND',
    25: 'IOUT_RN', 26: 'IOUT_RP', 27: 'GND', 28: '+5V_R', 29: '+5V_R', 30: '+5V_R', 31: '+5V_R',
    32: '+5V_R', 33: 'VREF_R', 34: 'GND', 35: 'EXT_RES_R', 36: 'EXT_RES_L', 37: '+5V_REF',
    38: 'VREF_L', 39: '+5V_L', 40: '+5V_L', 41: '+5V_L', 42: '+5V_L', 43: '+5V_L', 44: 'GND',
    45: 'IOUT_LP', 46: 'IOUT_LN', 47: 'GND', 48: '+5V_L', 49: '+5V_L', 50: 'GND', 51: 'GND',
    52: 'MCLK', 53: '+3V3', 54: 'DVDD2', 55: 'DVDD1', 56: 'RESETB', 57: 'GND'}
part('U10', 'bd34353_dac:BD34353MWV', 'BD34353MWV', 'bd34353_dac:ROHM_UQFN056V7070', bd, 'dac',
     note='I2C 0x1C (ADDR1 = ADDR2 = L)')

# decoupling, one 0.1 uF per supply pin group (place next to the pin)
for net, n in (('DVDD1', 3), ('DVDD2', 1), ('+3V3', 2), ('+5V_L', 4), ('+5V_R', 4), ('+5V_REF', 1)):
    for _ in range(n):
        C(net, 'GND', '0.1u', 'dac_dec')
C('DVDD1', 'GND', '100u 6.3V polymer', 'dac_dec', CPOLY, pol=True)
C('DVDD2', 'GND', '10u', 'dac_dec', C0805)
C('+3V3', 'GND', '10u', 'dac_dec', C0805)
C('+5V_L', 'GND', '100u 10V polymer', 'dac_dec', CPOLY, pol=True)
C('+5V_R', 'GND', '100u 10V polymer', 'dac_dec', CPOLY, pol=True)
C('+5V_L', 'GND', '10u', 'dac_dec', C0805)
C('+5V_R', 'GND', '10u', 'dac_dec', C0805)
C('+5V_REF', 'GND', '10u', 'dac_dec', C0805)
# VREF: the capacitor goes to AVCC_L / AVCC_R (datasheet Figure 41 note 1)
C('+5V_L', 'VREF_L', '100u 10V polymer', 'dac_ref', CPOLY, pol=True)
C('+5V_L', 'VREF_L', '0.1u', 'dac_ref')
C('+5V_R', 'VREF_R', '100u 10V polymer', 'dac_ref', CPOLY, pol=True)
C('+5V_R', 'VREF_R', '0.1u', 'dac_ref')
R('EXT_RES_L', 'GND', '910R 0.1% 25ppm', 'dac_ref')
R('EXT_RES_R', 'GND', '910R 0.1% 25ppm', 'dac_ref')

# digital interface
R('MCLK_IN', 'MCLK', '22R', 'dac_if')
R('BCK_IN', 'BCK', '33R', 'dac_if')
R('LRCK_IN', 'LRCK', '33R', 'dac_if')
R('DATA_IN', 'DATA', '33R', 'dac_if')
R('+3V3', 'I2C_SDA', '2.2k', 'dac_if', dnp=True)
R('+3V3', 'I2C_SCL', '2.2k', 'dac_if', dnp=True)
# RESETB: released about 0.15 s after +3V3 (the firmware also does the software reset, 00h)
R('+3V3', 'RESETB', '100k', 'dac_if')
C('RESETB', 'GND', '1u', 'dac_if')

# ---------------------------------------------------------------- I/V and differential LPF
# ROHM Figure 51: I/V 1k // 1500p, then an MFB 2nd-order low-pass, gain 0.5
# (11 Vpp differential -> 5.5 Vpp = 1.94 Vrms at 0 dBFS).
OPA = 'Amplifier_Operational:OPA1612AxD'
for ch, u_iv in (('L', 'U11'), ('R', 'U12')):
    p, n = f'IOUT_{ch}P', f'IOUT_{ch}N'
    vp, vn = f'IV_{ch}P', f'IV_{ch}N'
    part(u_iv, OPA, 'OPA1612AIDR', SOIC8,
         {1: vp, 2: p, 3: 'GND', 5: 'GND', 6: n, 7: vn, 4: '-11V', 8: '+11V'}, f'iv_{ch}', units=3)
    for out, inn in ((vp, p), (vn, n)):
        R(out, inn, '1k 0.1%', f'iv_{ch}')
        C(out, inn, '1500p C0G', f'iv_{ch}', C0603)
    C('+11V', 'GND', '0.1u', f'iv_{ch}')
    C('-11V', 'GND', '0.1u', f'iv_{ch}')
    C('+11V', 'GND', '4.7u 25V', f'iv_{ch}', C0805)
    C('-11V', 'GND', '4.7u 25V', f'iv_{ch}', C0805)

part('U13', OPA, 'OPA1612AIDR', SOIC8,
     {1: 'OUT_L', 2: 'DIF_LM', 3: 'DIF_LPI', 7: 'OUT_R', 6: 'DIF_RM', 5: 'DIF_RPI', 4: '-11V', 8: '+11V'},
     'diff', units=3)
C('+11V', 'GND', '0.1u', 'diff')
C('-11V', 'GND', '0.1u', 'diff')
C('+11V', 'GND', '4.7u 25V', 'diff', C0805)
C('-11V', 'GND', '4.7u 25V', 'diff', C0805)
for ch in ('L', 'R'):
    vp, vn = f'IV_{ch}P', f'IV_{ch}N'
    t, b = f'DIF_{ch}T', f'DIF_{ch}B'          # MFB summing nodes (top / bottom)
    m, pi, out = f'DIF_{ch}M', f'DIF_{ch}PI', f'OUT_{ch}'
    g = f'diff'
    R(vp, f'DIF_{ch}T1', '560R 0.1%', g)       # 560 + 560
    R(f'DIF_{ch}T1', t, '560R 0.1%', g)
    R(vn, f'DIF_{ch}B1', '560R 0.1%', g)
    R(f'DIF_{ch}B1', b, '560R 0.1%', g)
    C(t, b, '1000p C0G', g, C0603)             # 1000p // 330p across the two nodes
    C(t, b, '330p C0G', g, C0603)
    R(t, out, '560R 0.1%', g)                  # feedback
    R(t, m, '560R 0.1%', g)                    # to the - input
    C(m, out, '1500p C0G', g, C0603)
    R(b, 'GND', '560R 0.1%', g)
    R(b, pi, '560R 0.1%', g)
    C(pi, 'GND', '1500p C0G', g, C0603)

# ---------------------------------------------------------------- output, mute
# Series resistor + J112 shunt to GND. The JFET is ON (muted) with its gate at 0 V,
# so the output is muted whenever -11 V or the control is gone (power on / off).
for ch, q in (('L', 'Q3'), ('R', 'Q4')):
    R(f'OUT_{ch}', f'JACK_{ch}', '330R', 'out')
    part(q, 'Transistor_FET:MMBFJ112', 'MMBFJ112', SOT23, {1: f'JACK_{ch}', 2: 'GND', 3: 'MUTE_GATE'}, 'out')
part('J2', 'bd34353_dac:PJ-3420-A-SMT', 'PJ-3420-A-SMT', 'bd34353_dac:PJ-3420-A-SMT',
     {1: 'GND', 2: 'GND', 3: 'JACK_R', 4: 'JACK_L', 5: NC, 6: NC}, 'out')

# Mute logic: play only when SYS_SW is good for 5.7 s (TPS3808, CT = 1 uF) and
# DAC_MUTE is high. DAC_MUTE is pulled high here: Hi-Z from the DAP = play,
# low (PCA9536 IO1 through R39 on the DAP) = mute.
R('SYS_SW', 'SENSE', '649k', 'mute')
R('SENSE', 'GND', '100k', 'mute')                     # trip about 3.03 V
part('U14', 'Power_Supervisor:TPS3808DBV', 'TPS3808G01DBV', 'Package_TO_SOT_SMD:SOT-23-6',
     {1: 'PWR_OK', 2: 'GND', 3: '+3V3', 4: 'MUTE_CT', 5: 'SENSE', 6: '+3V3'}, 'mute')
C('MUTE_CT', 'GND', '1u', 'mute', C0603)
C('+3V3', 'GND', '0.1u', 'mute')
R('+3V3', 'PWR_OK', '100k', 'mute')
R('+3V3', 'DAC_MUTE', '100k', 'mute')
part('U15', '74xGxx:74LVC1G00', 'SN74LVC1G00DBV', SOT235,
     {1: 'PWR_OK', 2: 'DAC_MUTE', 3: 'GND', 4: 'MUTE_REQ', 5: '+3V3'}, 'mute')
C('+3V3', 'GND', '0.1u', 'mute')
# MUTE_REQ low -> Q1 (PNP) on -> Q2 (NPN, emitter at -11 V) on -> gate to -11 V -> play
R('MUTE_REQ', 'Q1_B', '10k', 'mute')
R('+3V3', 'Q1_B', '100k', 'mute')
part('Q1', 'Transistor_BJT:MMBT3906', 'MMBT3906', SOT23, {1: 'Q1_B', 2: '+3V3', 3: 'Q1_C'}, 'mute')
R('Q1_C', 'Q2_B', '47k', 'mute')
R('Q2_B', '-11V', '100k', 'mute')
part('Q2', 'Transistor_BJT:MMBT3904', 'MMBT3904', SOT23, {1: 'Q2_B', 2: '-11V', 3: 'MUTE_GATE'}, 'mute')
R('MUTE_GATE', 'GND', '1M', 'mute')

# ---------------------------------------------------------------- power flags (ERC)
PWR_FLAGS = ['SYS_SW', 'GND', 'SYS_SW_D']

GROUP_TITLES = {
    'conn': 'DAP connector (MINUET DAP PICO J4)', 'mech': 'Mounting',
    'pwr_in': 'TPS65131 module (+-12.1 V)', 'pwr_dig': 'Digital supplies (3.3 V, 1.5 V x 2)',
    'pwr_ana': 'Analog supplies (+-11 V, 5 V x 3)', 'dac': 'BD34353MWV',
    'dac_dec': 'DAC decoupling', 'dac_ref': 'VREF / EXT_RES', 'dac_if': 'Digital interface',
    'iv_L': 'I/V  Lch', 'iv_R': 'I/V  Rch', 'diff': 'Differential MFB low-pass (gain 0.5)',
    'out': 'Output / JFET mute / jack', 'mute': 'Mute control',
}

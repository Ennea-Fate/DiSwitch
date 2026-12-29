use std::ffi::c_void;
use std::mem::size_of;
use std::ptr::{null, null_mut};

const INPUT_SOURCE: u8 = 0x60;
const PATH_SIZE: usize = 128;
const SOURCE_LIMIT: usize = 32;
const MSI_E16: [u8; 4] = [0x11, 0x12, 0x0f, 0x10];
const NOT_FOUND: u32 = 0xe0010001;
const WRITE_FAILED: u32 = 0xe0010002;
const READ_FAILED: u32 = 0xe0010003;
const BAD_ARGUMENT: u32 = 0xe0010004;

type Handle = *mut c_void;

#[repr(C)]
pub struct DisplayRow {
    path: [u16; PATH_SIZE],
    name: [u16; PATH_SIZE],
    sources: [u8; SOURCE_LIMIT],
    source_count: u8,
    is_msi_e16: u8,
}

#[repr(C)]
struct MonitorInfo {
    size: u32,
    monitor: [i32; 4],
    work_area: [i32; 4],
    flags: u32,
    name: [u16; 32],
}

#[repr(C)]
struct DisplayDevice {
    size: u32,
    name: [u16; 32],
    description: [u16; 128],
    flags: u32,
    id: [u16; PATH_SIZE],
    key: [u16; 128],
}

#[repr(C)]
struct PhysicalMonitor {
    handle: Handle,
    description: [u16; 128],
}

#[link(name = "user32")]
extern "system" {
    fn EnumDisplayMonitors(
        dc: Handle,
        clip: *const c_void,
        callback: unsafe extern "system" fn(Handle, Handle, *const c_void, isize) -> i32,
        data: isize,
    ) -> i32;
    fn GetMonitorInfoW(monitor: Handle, info: *mut MonitorInfo) -> i32;
    fn EnumDisplayDevicesW(
        adapter: *const u16,
        index: u32,
        device: *mut DisplayDevice,
        flags: u32,
    ) -> i32;
}

#[link(name = "dxva2")]
extern "system" {
    fn GetNumberOfPhysicalMonitorsFromHMONITOR(monitor: Handle, count: *mut u32) -> i32;
    fn GetPhysicalMonitorsFromHMONITOR(
        monitor: Handle,
        count: u32,
        monitors: *mut PhysicalMonitor,
    ) -> i32;
    fn DestroyPhysicalMonitors(count: u32, monitors: *mut PhysicalMonitor) -> i32;
    fn GetCapabilitiesStringLength(monitor: Handle, length: *mut u32) -> i32;
    fn CapabilitiesRequestAndCapabilitiesReply(
        monitor: Handle,
        buffer: *mut u8,
        length: u32,
    ) -> i32;
    fn GetVCPFeatureAndVCPFeatureReply(
        monitor: Handle,
        feature: u8,
        kind: *mut u32,
        current: *mut u32,
        maximum: *mut u32,
    ) -> i32;
    fn SetVCPFeature(monitor: Handle, feature: u8, value: u32) -> i32;
}

#[link(name = "advapi32")]
extern "system" {
    fn RegGetValueW(
        parent: Handle,
        subkey: *const u16,
        name: *const u16,
        flags: u32,
        kind: *mut u32,
        data: *mut u8,
        size: *mut u32,
    ) -> i32;
}

#[link(name = "kernel32")]
extern "system" {
    fn GetLastError() -> u32;
}

struct Physical(PhysicalMonitor);

impl Drop for Physical {
    fn drop(&mut self) {
        unsafe { DestroyPhysicalMonitors(1, &mut self.0) };
    }
}

struct Display {
    path: [u16; PATH_SIZE],
    description: [u16; 128],
    logical: Handle,
}

impl Display {
    fn physical(&self) -> Option<Physical> {
        let mut count = 0;
        if unsafe { GetNumberOfPhysicalMonitorsFromHMONITOR(self.logical, &mut count) } == 0
            || count != 1
        {
            return None;
        }
        let mut monitor = PhysicalMonitor {
            handle: null_mut(),
            description: [0; 128],
        };
        (unsafe { GetPhysicalMonitorsFromHMONITOR(self.logical, 1, &mut monitor) } != 0)
            .then(|| Physical(monitor))
    }
}

fn display_for_monitor(logical: Handle) -> Option<Display> {
    let mut info: MonitorInfo = unsafe { std::mem::zeroed() };
    info.size = size_of::<MonitorInfo>() as u32;
    if unsafe { GetMonitorInfoW(logical, &mut info) } == 0 {
        return None;
    }

    let mut selected = None;
    for index in 0.. {
        let mut device: DisplayDevice = unsafe { std::mem::zeroed() };
        device.size = size_of::<DisplayDevice>() as u32;
        // EDD_GET_DEVICE_INTERFACE_NAME returns the per-monitor device path.
        if unsafe { EnumDisplayDevicesW(info.name.as_ptr(), index, &mut device, 1) } == 0 {
            break;
        }
        if device.flags & 1 == 0 || device.id[0] == 0 {
            continue;
        }
        // A cloned desktop can map to multiple physical displays. Never guess.
        if selected.is_some() {
            return None;
        }
        selected = Some(Display {
            path: device.id,
            description: device.description,
            logical,
        });
    }
    selected
}

fn displays() -> Vec<Display> {
    unsafe extern "system" fn collect(
        logical: Handle,
        _: Handle,
        _: *const c_void,
        data: isize,
    ) -> i32 {
        let list = unsafe { &mut *(data as *mut Vec<Display>) };
        if let Some(display) = display_for_monitor(logical) {
            list.push(display);
        }
        1
    }
    let mut list = Vec::new();
    unsafe { EnumDisplayMonitors(null_mut(), null(), collect, &mut list as *mut _ as isize) };
    list
}

fn from_wide(value: &[u16]) -> String {
    let length = value.iter().position(|&item| item == 0).unwrap_or(value.len());
    String::from_utf16_lossy(&value[..length])
}

fn to_fixed_wide(value: &str) -> [u16; PATH_SIZE] {
    let mut result = [0; PATH_SIZE];
    for (out, unit) in result.iter_mut().take(PATH_SIZE - 1).zip(value.encode_utf16()) {
        *out = unit;
    }
    result
}

fn edid_name(path: &str) -> Option<String> {
    let (class, suffix) = path.strip_prefix(r"\\?\")?.split_once('#')?;
    let (hardware, suffix) = suffix.split_once('#')?;
    let (instance, _) = suffix.split_once('#')?;
    if !class.eq_ignore_ascii_case("DISPLAY") {
        return None;
    }
    let subkey: Vec<u16> =
        format!(r"SYSTEM\CurrentControlSet\Enum\DISPLAY\{hardware}\{instance}\Device Parameters")
            .encode_utf16()
            .chain([0])
            .collect();
    let mut edid = [0u8; 4096];
    let mut size = edid.len() as u32;
    let name = [b'E' as u16, b'D' as u16, b'I' as u16, b'D' as u16, 0];
    // HKEY_LOCAL_MACHINE is a sign-extended predefined handle on x64.
    let hklm = 0x80000002u32 as i32 as isize as Handle;
    let result = unsafe {
        RegGetValueW(hklm, subkey.as_ptr(), name.as_ptr(), 8, null_mut(), edid.as_mut_ptr(), &mut size)
    };
    if result != 0 || size < 128 {
        return None;
    }

    edid[54..126].chunks_exact(18).find_map(|descriptor| {
        if descriptor[..5] != [0, 0, 0, 0xfc, 0] {
            return None;
        }
        let end = descriptor[5..].iter().position(|&byte| byte == 10 || byte == 0);
        let text = std::str::from_utf8(&descriptor[5..5 + end.unwrap_or(13)]).ok()?.trim();
        (!text.is_empty()).then(|| text.to_owned())
    })
}

fn input_values(capabilities: &str) -> Vec<u8> {
    let lowercase = capabilities.to_ascii_lowercase();
    let Some((_, rest)) = lowercase.split_once("vcp") else {
        return Vec::new();
    };
    let Some(rest) = rest.trim_start().strip_prefix('(') else {
        return Vec::new();
    };
    let mut entries = rest;
    loop {
        entries = entries.trim_start();
        let end = entries.find(|ch: char| !ch.is_ascii_hexdigit()).unwrap_or(entries.len());
        if end == 0 {
            return Vec::new();
        }
        let feature = &entries[..end];
        entries = entries[end..].trim_start();
        if let Some(values) = entries.strip_prefix('(') {
            let Some((values, after)) = values.split_once(')') else {
                return Vec::new();
            };
            if feature == "60" {
                let mut sources = Vec::new();
                for code in values.split_ascii_whitespace().filter_map(|s| u8::from_str_radix(s, 16).ok()) {
                    if code != 0 && !sources.contains(&code) && sources.len() < SOURCE_LIMIT {
                        sources.push(code);
                    }
                }
                return sources;
            }
            entries = after;
        }
    }
}

fn advertised_inputs(monitor: Handle) -> Vec<u8> {
    let mut length = 0;
    if unsafe { GetCapabilitiesStringLength(monitor, &mut length) } == 0
        || !(2..=16384).contains(&length)
    {
        return Vec::new();
    }
    let mut buffer = vec![0; length as usize];
    if unsafe { CapabilitiesRequestAndCapabilitiesReply(monitor, buffer.as_mut_ptr(), length) } == 0 {
        return Vec::new();
    }
    let end = buffer.iter().position(|&byte| byte == 0).unwrap_or(buffer.len());
    input_values(&String::from_utf8_lossy(&buffer[..end]))
}

fn detect_row(display: &Display) -> Option<DisplayRow> {
    let physical = display.physical()?;
    let path = from_wide(&display.path);
    let is_msi_e16 = path.to_ascii_uppercase().contains("#MSI5DD2#");
    let mut name = edid_name(&path).unwrap_or_else(|| from_wide(&display.description));
    if is_msi_e16 {
        name = "MSI MAG 322UP QD-OLED E16".to_owned();
    }
    let mut sources = advertised_inputs(physical.0.handle);
    if sources.is_empty() && is_msi_e16 {
        let (mut value, mut max) = (0, 0);
        let status = unsafe {
            GetVCPFeatureAndVCPFeatureReply(
                physical.0.handle, INPUT_SOURCE, null_mut(), &mut value, &mut max,
            )
        };
        if status != 0 {
            sources.extend(MSI_E16);
        }
    }
    if sources.is_empty() {
        return None;
    }
    let mut row = DisplayRow {
        path: display.path,
        name: to_fixed_wide(&name),
        sources: [0; SOURCE_LIMIT],
        source_count: sources.len() as u8,
        is_msi_e16: u8::from(is_msi_e16),
    };
    row.sources[..sources.len()].copy_from_slice(&sources);
    Some(row)
}

/// Caller provides a writable array of `capacity` rows.
#[no_mangle]
pub unsafe extern "C" fn pk_detect(buffer: *mut DisplayRow, capacity: u32) -> u32 {
    if buffer.is_null() || capacity == 0 {
        return 0;
    }
    let mut written = 0;
    for row in displays().iter().filter_map(detect_row).take(capacity as usize) {
        unsafe { buffer.add(written).write(row) };
        written += 1;
    }
    written as u32
}

/// Caller provides a UTF-16 device path with `length` code units.
#[no_mangle]
pub unsafe extern "C" fn pk_switch(path: *const u16, length: u32, source: u8) -> u32 {
    if path.is_null() || length == 0 || length as usize >= PATH_SIZE || source == 0 {
        return NOT_FOUND;
    }
    let path = from_wide(unsafe { std::slice::from_raw_parts(path, length as usize) });
    let Some(physical) = resolve(&path) else {
        return NOT_FOUND;
    };
    write_source(physical.0.handle, source)
}

fn resolve(path: &str) -> Option<Physical> {
    displays()
        .iter()
        .find(|display| from_wide(&display.path).eq_ignore_ascii_case(path))
        .and_then(Display::physical)
}

fn read_source(monitor: Handle) -> Option<u32> {
    let (mut value, mut maximum) = (0, 0);
    let status = unsafe {
        GetVCPFeatureAndVCPFeatureReply(monitor, INPUT_SOURCE, null_mut(), &mut value, &mut maximum)
    };
    (status != 0).then_some(value)
}

fn write_source(monitor: Handle, source: u8) -> u32 {
    if unsafe { SetVCPFeature(monitor, INPUT_SOURCE, u32::from(source)) } != 0 {
        return 0;
    }
    match unsafe { GetLastError() } {
        0 => WRITE_FAILED,
        error => error,
    }
}

/// The target that is not currently displayed. Unknown active inputs select `first`.
fn other_source(current: u32, first: u8, second: u8) -> u8 {
    if current == u32::from(first) {
        second
    } else {
        first
    }
}

/// Reads the active input of the display and switches to the other of the two targets.
/// `chosen` receives the input code that was written.
#[no_mangle]
pub unsafe extern "C" fn pk_toggle(
    path: *const u16,
    length: u32,
    first: u8,
    second: u8,
    chosen: *mut u8,
) -> u32 {
    if path.is_null() || length == 0 || length as usize >= PATH_SIZE || chosen.is_null() {
        return BAD_ARGUMENT;
    }
    if first == 0 || second == 0 || first == second {
        return BAD_ARGUMENT;
    }
    let path = from_wide(unsafe { std::slice::from_raw_parts(path, length as usize) });
    let Some(physical) = resolve(&path) else {
        return NOT_FOUND;
    };
    let Some(current) = read_source(physical.0.handle) else {
        return READ_FAILED;
    };
    let target = other_source(current, first, second);
    let status = write_source(physical.0.handle, target);
    if status == 0 {
        unsafe { *chosen = target };
    }
    status
}

#[cfg(test)]
mod tests {
    use super::{input_values, other_source};

    #[test]
    fn reads_only_the_input_source_entry() {
        let caps = "(model(FALCON)vcp(02 14(01 60) DF 60(11 12 0F 10) 62 8D)mswhql(1))";
        assert_eq!(input_values(caps), [17, 18, 15, 16]);
        assert!(input_values("(vcp(14(60) 10 12))").is_empty());
        assert!(input_values("(vcp(10 60 12))").is_empty());
        assert_eq!(input_values("(VCP (10 60 (17 17 xx 00 1A)))"), [23, 26]);
    }

    #[test]
    fn selects_the_inactive_target() {
        assert_eq!(other_source(0x0f, 0x0f, 0x10), 0x10);
        assert_eq!(other_source(0x10, 0x0f, 0x10), 0x0f);
        assert_eq!(other_source(0x10, 0x10, 0x0f), 0x0f);
        assert_eq!(other_source(0x0f, 0x10, 0x0f), 0x10);
        // An input outside the configured pair falls back to the first target.
        assert_eq!(other_source(0x12, 0x0f, 0x10), 0x0f);
        // Unreliable readings larger than one byte still resolve to a valid target.
        assert_eq!(other_source(0x10f, 0x0f, 0x10), 0x0f);
    }
}

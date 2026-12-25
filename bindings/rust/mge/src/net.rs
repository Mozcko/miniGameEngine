//! Networking (#383): transports (UDP or a deterministic simulator), client/server sessions and ECS
//! replication. Everything is polled with explicit time. Borrows encode the C API's destruction order: a
//! simulator outlives its endpoints, a transport outlives its server or client, a session outlives its
//! replication.

use crate::{check, cstring, sys, App, Entity, Error, Result};
use std::ffi::CString;
use std::marker::PhantomData;
use std::panic::{catch_unwind, AssertUnwindSafe};

/// A connected client's id on the server.
pub type ClientId = u32;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Channel {
    Unreliable,
    /// Ordered and resent until acknowledged
    Reliable,
}

impl Channel {
    fn raw(self) -> sys::mge_net_channel {
        match self {
            Channel::Unreliable => sys::MGE_NET_UNRELIABLE,
            Channel::Reliable => sys::MGE_NET_RELIABLE,
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum NetEventKind {
    Connected,
    Disconnected,
    Message,
}

/// A session event; messages own a copy of their bytes.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct NetEvent {
    pub kind: NetEventKind,
    /// On a client: its own id
    pub client: ClientId,
    /// Disconnects: 1 requested, 2 timed out, 3 rejected, 4 server full, 5 kicked
    pub reason: i32,
    pub channel: Channel,
    pub data: Vec<u8>,
}

impl NetEvent {
    fn from_raw(e: &sys::mge_net_event) -> Self {
        let data = if e.data.is_null() || e.size == 0 {
            Vec::new()
        } else {
            // SAFETY: the C API keeps `size` bytes valid until the next poll; we copy them now
            unsafe { std::slice::from_raw_parts(e.data, e.size) }.to_vec()
        };
        Self {
            kind: match e.type_ {
                sys::MGE_NET_CONNECTED => NetEventKind::Connected,
                sys::MGE_NET_DISCONNECTED => NetEventKind::Disconnected,
                _ => NetEventKind::Message,
            },
            client: e.client,
            reason: e.reason,
            channel: if e.channel == sys::MGE_NET_RELIABLE {
                Channel::Reliable
            } else {
                Channel::Unreliable
            },
            data,
        }
    }
}

/// Session settings; both sides must use the same `protocol_id`.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct NetConfig {
    pub protocol_id: u32,
    /// Seconds of silence before a disconnect
    pub timeout: f64,
    /// Server only
    pub max_clients: u32,
}

impl Default for NetConfig {
    fn default() -> Self {
        let raw = default_config();
        Self {
            protocol_id: raw.protocol_id,
            timeout: raw.timeout,
            max_clients: raw.max_clients,
        }
    }
}

fn default_config() -> sys::mge_net_config {
    // SAFETY: a zeroed POD struct filled by the C API
    let mut raw: sys::mge_net_config = unsafe { std::mem::zeroed() };
    raw.struct_size = std::mem::size_of::<sys::mge_net_config>();
    unsafe { sys::mge_net_config_default(&mut raw) };
    raw
}

impl NetConfig {
    fn raw(&self) -> sys::mge_net_config {
        sys::mge_net_config {
            protocol_id: self.protocol_id,
            timeout: self.timeout,
            max_clients: self.max_clients,
            ..default_config()
        }
    }
}

/// Simulated network conditions (one-way latency).
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct NetConditions {
    pub latency_ms: f32,
    pub jitter_ms: f32,
    /// 0..1
    pub loss: f32,
    /// 0..1
    pub duplicate: f32,
}

/// A deterministic in-memory network for tests; its clock only moves with [`NetSimulator::advance`].
pub struct NetSimulator {
    raw: *mut sys::mge_net_simulator,
}

impl NetSimulator {
    pub fn new(seed: u64) -> Self {
        Self {
            raw: unsafe { sys::mge_net_simulator_create(seed) },
        }
    }
    /// A transport bound to `port` on the simulated network.
    pub fn endpoint(&self, port: u16) -> Option<Transport<'_>> {
        Transport::from_raw(unsafe { sys::mge_net_simulator_endpoint(self.raw, port) })
    }
    pub fn set_conditions(&self, conditions: NetConditions) {
        let raw = sys::mge_net_conditions {
            latency_ms: conditions.latency_ms,
            jitter_ms: conditions.jitter_ms,
            loss: conditions.loss,
            duplicate: conditions.duplicate,
        };
        unsafe { sys::mge_net_simulator_set_conditions(self.raw, &raw) }
    }
    pub fn advance(&self, seconds: f64) {
        unsafe { sys::mge_net_simulator_advance(self.raw, seconds) }
    }
    /// The simulated clock, in seconds.
    pub fn now(&self) -> f64 {
        unsafe { sys::mge_net_simulator_now(self.raw) }
    }
}

impl Drop for NetSimulator {
    fn drop(&mut self) {
        unsafe { sys::mge_net_simulator_destroy(self.raw) }
    }
}

/// Sends and receives datagrams: a UDP socket (`'static`) or a simulator endpoint.
pub struct Transport<'s> {
    raw: *mut sys::mge_net_transport,
    _source: PhantomData<&'s NetSimulator>,
}

impl Transport<'static> {
    /// Opens a UDP socket (port 0 = any free port).
    pub fn udp(port: u16) -> Option<Self> {
        Self::from_raw(unsafe { sys::mge_net_udp_open(port) })
    }
}

impl<'s> Transport<'s> {
    fn from_raw(raw: *mut sys::mge_net_transport) -> Option<Self> {
        (!raw.is_null()).then_some(Self {
            raw,
            _source: PhantomData,
        })
    }
    pub fn port(&self) -> u16 {
        unsafe { sys::mge_net_transport_port(self.raw) }
    }
}

impl Drop for Transport<'_> {
    fn drop(&mut self) {
        unsafe { sys::mge_net_transport_destroy(self.raw) }
    }
}

fn bytes_arg(data: &[u8]) -> (*const std::ffi::c_void, usize) {
    (data.as_ptr().cast(), data.len())
}

/// Accepts clients over a transport.
pub struct NetServer<'t> {
    raw: *mut sys::mge_net_server,
    _transport: PhantomData<&'t ()>,
}

impl<'t> NetServer<'t> {
    pub fn new(transport: &'t Transport<'_>, config: Option<&NetConfig>) -> Option<Self> {
        let raw_config = config.map(NetConfig::raw);
        let raw = unsafe {
            sys::mge_net_server_create(
                transport.raw,
                raw_config.as_ref().map_or(std::ptr::null(), |c| c),
            )
        };
        (!raw.is_null()).then_some(Self {
            raw,
            _transport: PhantomData,
        })
    }
    pub fn update(&self, now: f64) {
        unsafe { sys::mge_net_server_update(self.raw, now) }
    }
    pub fn poll(&self) -> Option<NetEvent> {
        let mut e: sys::mge_net_event = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_net_server_poll(self.raw, &mut e) }.then(|| NetEvent::from_raw(&e))
    }
    pub fn send(&self, client: ClientId, channel: Channel, data: &[u8]) -> bool {
        let (p, n) = bytes_arg(data);
        unsafe { sys::mge_net_server_send(self.raw, client, channel.raw(), p, n) }
    }
    pub fn broadcast(&self, channel: Channel, data: &[u8]) {
        let (p, n) = bytes_arg(data);
        unsafe { sys::mge_net_server_broadcast(self.raw, channel.raw(), p, n) }
    }
    pub fn kick(&self, client: ClientId) {
        unsafe { sys::mge_net_server_kick(self.raw, client) }
    }
    pub fn client_count(&self) -> u32 {
        unsafe { sys::mge_net_server_client_count(self.raw) }
    }
}

impl Drop for NetServer<'_> {
    fn drop(&mut self) {
        unsafe { sys::mge_net_server_destroy(self.raw) }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum ClientState {
    Disconnected,
    Connecting,
    Connected,
}

/// Connects to a server over a transport.
pub struct NetClient<'t> {
    raw: *mut sys::mge_net_client,
    _transport: PhantomData<&'t ()>,
}

impl<'t> NetClient<'t> {
    pub fn new(transport: &'t Transport<'_>, config: Option<&NetConfig>) -> Option<Self> {
        let raw_config = config.map(NetConfig::raw);
        let raw = unsafe {
            sys::mge_net_client_create(
                transport.raw,
                raw_config.as_ref().map_or(std::ptr::null(), |c| c),
            )
        };
        (!raw.is_null()).then_some(Self {
            raw,
            _transport: PhantomData,
        })
    }
    /// Starts connecting to `"host:port"`.
    pub fn connect(&self, address: &str, now: f64) -> Result<()> {
        let address: CString = cstring(address);
        check(unsafe { sys::mge_net_client_connect(self.raw, address.as_ptr(), now) })
    }
    pub fn disconnect(&self) {
        unsafe { sys::mge_net_client_disconnect(self.raw) }
    }
    pub fn update(&self, now: f64) {
        unsafe { sys::mge_net_client_update(self.raw, now) }
    }
    pub fn poll(&self) -> Option<NetEvent> {
        let mut e: sys::mge_net_event = unsafe { std::mem::zeroed() };
        unsafe { sys::mge_net_client_poll(self.raw, &mut e) }.then(|| NetEvent::from_raw(&e))
    }
    pub fn send(&self, channel: Channel, data: &[u8]) -> bool {
        let (p, n) = bytes_arg(data);
        unsafe { sys::mge_net_client_send(self.raw, channel.raw(), p, n) }
    }
    pub fn state(&self) -> ClientState {
        match unsafe { sys::mge_net_client_get_state(self.raw) } {
            sys::MGE_NET_CLIENT_CONNECTING => ClientState::Connecting,
            sys::MGE_NET_CLIENT_CONNECTED => ClientState::Connected,
            _ => ClientState::Disconnected,
        }
    }
    /// The id the server gave this client; None until connected.
    pub fn id(&self) -> Option<ClientId> {
        let id = unsafe { sys::mge_net_client_get_id(self.raw) };
        (id != sys::MGE_NET_NO_CLIENT).then_some(id)
    }
    pub fn rtt_ms(&self) -> f32 {
        unsafe { sys::mge_net_client_rtt_ms(self.raw) }
    }
}

impl Drop for NetClient<'_> {
    fn drop(&mut self) {
        unsafe { sys::mge_net_client_destroy(self.raw) }
    }
}

/// Applies one player's input to its entity, on both sides (prediction and authority).
pub type InputFn = Box<dyn FnMut(&mut App, Entity, &[u8], f32)>;

unsafe extern "C" fn input_trampoline(
    app: *mut sys::mge_app,
    entity: sys::mge_entity,
    input: *const u8,
    size: usize,
    dt: f32,
    user: *mut std::ffi::c_void,
) {
    // SAFETY: user points to the InputFn boxed in the live replication object
    let f = unsafe { &mut *(user as *mut InputFn) };
    let bytes: &[u8] = if input.is_null() || size == 0 {
        &[]
    } else {
        // SAFETY: the C API passes `size` valid bytes for the call
        unsafe { std::slice::from_raw_parts(input, size) }
    };
    let mut app = App {
        raw: app,
        _main_thread: PhantomData,
    };
    if catch_unwind(AssertUnwindSafe(|| f(&mut app, Entity(entity), bytes, dt))).is_err() {
        crate::callbacks::mark_panicked();
    }
}

fn component_names(components: &[&str]) -> (Vec<CString>, Vec<*const std::ffi::c_char>) {
    let owned: Vec<CString> = components.iter().map(|c| cstring(c)).collect();
    let ptrs = owned.iter().map(|c| c.as_ptr()).collect();
    (owned, ptrs)
}

fn null_entity_error() -> Error {
    Error {
        code: sys::MGE_ERROR_INVALID_ARGUMENT,
        message: "null entity".into(),
    }
}

/// Server side of ECS replication: sends snapshots of replicated entities (their Transform plus the named
/// reflected components; empty = Transform only) and applies client input.
pub struct ReplicationServer<'n> {
    raw: *mut sys::mge_replication_server,
    input: Option<Box<InputFn>>,
    _session: PhantomData<&'n ()>,
}

impl<'n> ReplicationServer<'n> {
    pub fn new(app: &mut App, server: &'n NetServer<'_>, components: &[&str]) -> Option<Self> {
        let (_owned, ptrs) = component_names(components);
        let raw = unsafe {
            sys::mge_replication_server_create(app.raw, server.raw, ptrs.as_ptr(), ptrs.len())
        };
        (!raw.is_null()).then_some(Self {
            raw,
            input: None,
            _session: PhantomData,
        })
    }
    /// owner None = server-owned.
    pub fn replicate(&self, entity: Entity, owner: Option<ClientId>) -> Result<()> {
        if entity == Entity::NULL {
            return Err(null_entity_error());
        }
        check(unsafe {
            sys::mge_replication_server_replicate(
                self.raw,
                entity.0 as _,
                owner.unwrap_or(sys::MGE_NET_NO_CLIENT),
            )
        })
    }
    pub fn set_input(&mut self, f: impl FnMut(&mut App, Entity, &[u8], f32) + 'static) {
        let mut boxed: Box<InputFn> = Box::new(Box::new(f));
        let user = &mut *boxed as *mut InputFn as *mut std::ffi::c_void;
        unsafe { sys::mge_replication_server_set_input(self.raw, Some(input_trampoline), user) };
        self.input = Some(boxed); // The previous closure is no longer referenced by C
    }
    /// Updates the session too (no separate [`NetServer::update`]).
    pub fn update(&self, now: f64, dt: f32) {
        unsafe { sys::mge_replication_server_update(self.raw, now, dt) }
    }
}

impl Drop for ReplicationServer<'_> {
    fn drop(&mut self) {
        unsafe { sys::mge_replication_server_destroy(self.raw) }
        self.input.take();
    }
}

/// Client side of ECS replication: mirrors the server's entities, predicts its own with the same input
/// function and interpolates the rest.
pub struct ReplicationClient<'n> {
    raw: *mut sys::mge_replication_client,
    input: Option<Box<InputFn>>,
    _session: PhantomData<&'n ()>,
}

impl<'n> ReplicationClient<'n> {
    pub fn new(app: &mut App, client: &'n NetClient<'_>, components: &[&str]) -> Option<Self> {
        let (_owned, ptrs) = component_names(components);
        let raw = unsafe {
            sys::mge_replication_client_create(app.raw, client.raw, ptrs.as_ptr(), ptrs.len())
        };
        (!raw.is_null()).then_some(Self {
            raw,
            input: None,
            _session: PhantomData,
        })
    }
    pub fn set_input(&mut self, f: impl FnMut(&mut App, Entity, &[u8], f32) + 'static) {
        let mut boxed: Box<InputFn> = Box::new(Box::new(f));
        let user = &mut *boxed as *mut InputFn as *mut std::ffi::c_void;
        unsafe { sys::mge_replication_client_set_input(self.raw, Some(input_trampoline), user) };
        self.input = Some(boxed);
    }
    /// Sends this step's input (may be empty) and applies snapshots; updates the session too.
    pub fn update(&self, now: f64, dt: f32, input: &[u8]) {
        let (p, n) = bytes_arg(input);
        unsafe { sys::mge_replication_client_update(self.raw, now, dt, p, n) }
    }
    /// Moves remote entities to their interpolated poses; call before drawing.
    pub fn interpolate(&self, now: f64) {
        unsafe { sys::mge_replication_client_interpolate(self.raw, now) }
    }
    /// The entity this client owns (predicted locally), if any.
    pub fn owned_entity(&self) -> Option<Entity> {
        let e = Entity(unsafe { sys::mge_replication_client_owned_entity(self.raw) } as u64);
        (e != Entity::NULL).then_some(e)
    }
    pub fn entity_count(&self) -> u32 {
        unsafe { sys::mge_replication_client_entity_count(self.raw) }
    }
}

impl Drop for ReplicationClient<'_> {
    fn drop(&mut self) {
        unsafe { sys::mge_replication_client_destroy(self.raw) }
        self.input.take();
    }
}

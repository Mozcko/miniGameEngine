//! Sessions over the deterministic simulator and ECS replication (mirrors tests/c/test_c_worlds.c).
use mge::net::{
    Channel, ClientState, NetClient, NetConditions, NetEventKind, NetServer, NetSimulator,
    ReplicationClient, ReplicationServer,
};
use mge::{App, Config, Entity, Game};
use std::cell::Cell;
use std::rc::Rc;

#[test]
fn a_client_connects_exchanges_messages_and_is_kicked() {
    let sim = NetSimulator::new(7);
    let server_port = sim.endpoint(4000).unwrap();
    let client_port = sim.endpoint(4001).unwrap();
    assert_eq!(server_port.port(), 4000);
    sim.set_conditions(NetConditions {
        latency_ms: 20.0,
        ..Default::default()
    });
    let server = NetServer::new(&server_port, None).unwrap();
    let client = NetClient::new(&client_port, None).unwrap();
    assert!(client.connect("not an address", 0.0).is_err());
    client.connect("127.0.0.1:4000", 0.0).unwrap();
    assert_eq!(client.state(), ClientState::Connecting);

    let mut connected = None;
    let mut hello = Vec::new();
    for _ in 0..240 {
        let now = sim.now();
        client.update(now);
        server.update(now);
        while let Some(e) = server.poll() {
            if e.kind == NetEventKind::Connected {
                connected = Some(e.client);
                assert!(server.send(e.client, Channel::Reliable, b"hello"));
            }
        }
        while let Some(e) = client.poll() {
            if e.kind == NetEventKind::Message {
                hello = e.data;
            }
        }
        if !hello.is_empty() {
            break;
        }
        sim.advance(1.0 / 60.0);
    }
    assert_eq!(hello, b"hello");
    assert_eq!(server.client_count(), 1);
    assert_eq!(client.state(), ClientState::Connected);
    assert_eq!(client.id(), connected);

    server.kick(connected.unwrap());
    let mut kicked = false;
    for _ in 0..120 {
        let now = sim.now();
        server.update(now);
        client.update(now);
        while server.poll().is_some() {}
        while let Some(e) = client.poll() {
            kicked |= e.kind == NetEventKind::Disconnected && e.reason == 5;
        }
        sim.advance(1.0 / 60.0);
    }
    assert!(kicked);
    assert_eq!(server.client_count(), 0);
}

struct Replication {
    result: Rc<Cell<i32>>,
}

impl Game for Replication {
    fn init(&mut self, app: &mut App) -> bool {
        let sim = NetSimulator::new(3);
        let server_port = sim.endpoint(5000).unwrap();
        let client_port = sim.endpoint(5001).unwrap();
        let server = NetServer::new(&server_port, None).unwrap();
        let client = NetClient::new(&client_port, None).unwrap();
        let mut rs = ReplicationServer::new(app, &server, &[]).unwrap();
        let mut rc = ReplicationClient::new(app, &client, &[]).unwrap();
        rs.set_input(|_, _, _, _| {});
        rc.set_input(|_, _, _, _| {});

        let crate_entity = app.create_entity();
        app.set_transform(crate_entity, &Default::default())
            .unwrap();
        rs.replicate(crate_entity, None).unwrap();
        assert!(rs.replicate(Entity::NULL, None).is_err());

        client.connect("127.0.0.1:5000", 0.0).unwrap();
        for _ in 0..240 {
            if rc.entity_count() > 0 {
                break;
            }
            let now = sim.now();
            rc.update(now, 1.0 / 60.0, &[]);
            rs.update(now, 1.0 / 60.0);
            while server.poll().is_some() {}
            while client.poll().is_some() {}
            sim.advance(1.0 / 60.0);
        }
        rc.interpolate(sim.now());
        self.result.set(if rc.entity_count() != 1 {
            2
        } else if rc.owned_entity().is_some() {
            3
        } else {
            0
        });
        true
    }
    fn update(&mut self, app: &mut App, _dt: f32) {
        app.request_stop();
    }
}

#[test]
fn a_server_entity_reaches_the_client() {
    let result = Rc::new(Cell::new(1));
    let game = Replication {
        result: result.clone(),
    };
    assert_eq!(mge::run(&Config::headless(0), game), 0);
    assert_eq!(result.get(), 0);
}

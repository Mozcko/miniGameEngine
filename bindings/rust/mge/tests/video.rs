//! Video files (mirrors tests/c/test_c_video.c)
use mge::video::{Video, VideoOptions};
use mge::{App, Config, Game};
use std::cell::Cell;
use std::rc::Rc;

#[derive(Default)]
struct Cinema {
    video: Option<Video>,
    pictures: i32,
    done: Rc<Cell<bool>>,
}

impl Game for Cinema {
    fn init(&mut self, app: &mut App) -> bool {
        let mut options = VideoOptions::default();
        assert!(Video::open(app, "videos/missing.mpg", &options).is_err());
        options.paused = true;
        let mut video = Video::open(app, "videos/race.mpg", &options).unwrap();
        let info = video.info();
        assert_eq!((info.width, info.height, info.frame_rate), (320, 180, 30.0));
        assert!(info.has_audio && info.seconds > 5.0 && info.seconds < 15.0);
        assert!(!video.playing() && !video.ended() && video.pixels().is_empty());
        video.set_volume(0.5);
        video.play();
        self.video = Some(video);
        true
    }

    fn update(&mut self, app: &mut App, _dt: f32) {
        let video = self.video.as_mut().unwrap();
        if video.update(0.001) {
            self.pictures += 1;
        }
        if self.pictures < 3 && !video.ended() {
            return;
        }
        assert_eq!(self.pictures, 3);
        assert_eq!(video.pixels().len(), 320 * 180 * 4);
        assert_eq!(video.pixels()[3], 255);
        assert!(video.texture().is_none()); // Headless there is none
        video.pause();
        let now = video.time();
        video.update(1.0);
        assert!(video.time() == now && now > 0.0);
        video.seek(3.0);
        assert_eq!(video.time(), 3.0);
        video.play();
        for _ in 0..200 {
            video.update(0.1);
        }
        assert!(video.ended());
        video.set_looping(true);
        video.play();
        assert_eq!(video.time(), 0.0);
        for _ in 0..200 {
            video.update(0.1);
        }
        assert!(video.playing());
        self.done.set(true);
        app.request_stop();
    }
}

#[test]
fn videos_play_jump_and_end() {
    let done = Rc::new(Cell::new(false));
    let game = Cinema {
        done: done.clone(),
        ..Default::default()
    };
    let config = Config {
        headless: true,
        ..Default::default()
    };
    assert_eq!(mge::run(&config, game), 0);
    assert!(done.get());
}

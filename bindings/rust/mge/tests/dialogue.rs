//! Localization and dialogue (headless, no app).
use mge::{Dialogue, DialogueStep, Localization};

const SCRIPT: &str = "title: Start
---
<<set $gold to 5>>
Guard: Halt! Who goes there? #line:line_greet
<<shake 0.5 \"hard hit\">>
-> Bribe him <<if $gold >= 10>>
    Guard: Fine, pass.
-> Talk
    Guard: Nice try, {$name}.
    <<jump End>>
===
title: End
---
The gate stays shut.
===
";

#[test]
fn localization_translates_and_pluralizes() {
    let mut loc = Localization::new();
    loc.load_csv("key,en,es\nhello,Hello,Hola\napples.one,{n} apple,{n} manzana\napples.other,{n} apples,{n} manzanas\n")
        .unwrap();
    assert_eq!(loc.tr("hello"), "Hello");
    assert_eq!(loc.tr("missing"), "missing");
    assert_eq!(loc.tr_plural("apples", 1), "1 apple");
    assert_eq!(loc.tr_plural("apples", 3), "3 apples");
    loc.set_language("es");
    assert_eq!(loc.language(), "es");
    assert_eq!(loc.tr("hello"), "Hola");
    let err = loc.load_csv("key,en\n\"unterminated,x\n").unwrap_err();
    assert!(!err.message.is_empty());
}

#[test]
fn dialogue_runs_branches_saves_and_localizes() {
    // The localization outlives the dialogue that borrows it
    let mut loc = Localization::new();
    loc.load_csv("key,en,es\nline_greet,Good evening,Buenas noches\n")
        .unwrap();
    loc.set_language("es");
    assert!(Dialogue::new("title: Bad\n---\n<<if>>\n===\n").is_err());
    let mut d = Dialogue::new(SCRIPT).unwrap();
    assert!(d.has_node("End"));
    assert!(!d.start("Nowhere"));
    d.set_string("name", "Ana");
    assert!(d.start("Start"));

    assert_eq!(d.advance(), DialogueStep::Line);
    assert_eq!(d.line_speaker(), "Guard");
    assert_eq!(d.line_text(), "Halt! Who goes there?");
    assert_eq!(d.line_id(), "line_greet");
    assert!((d.number("gold") - 5.0).abs() < 1e-9);

    assert_eq!(d.advance(), DialogueStep::Command);
    assert_eq!(d.command_name(), "shake");
    let args = d.command_args();
    assert_eq!(args.len(), 2);
    assert_eq!(args[0], "0.5");

    assert_eq!(d.advance(), DialogueStep::Options);
    assert_eq!(d.current_step(), DialogueStep::Options);
    assert_eq!(d.option_count(), 2);
    assert_eq!(d.option_text(0), "Bribe him");
    assert!(!d.option_available(0));
    assert!(d.option_available(1));

    let saved = d.save();
    assert!(saved.len() > 2);
    assert!(d.choose(5).is_err());
    d.choose(1).unwrap();
    assert_eq!(d.advance(), DialogueStep::Line);
    assert_eq!(d.line_text(), "Nice try, Ana.");
    assert_eq!(d.advance(), DialogueStep::Line);
    assert_eq!(d.line_text(), "The gate stays shut.");
    assert_eq!(d.line_speaker(), "");
    assert_eq!(d.advance(), DialogueStep::End);
    assert_eq!(d.visit_count("End"), 1);

    assert!(d.restore(&saved));
    assert_eq!(d.current_step(), DialogueStep::Options);
    assert!(!d.restore("{not json"));

    d.set_localization(Some(&loc));
    d.set_bool("seen", true);
    assert!(d.bool("seen"));
    assert!(d.start("Start"));
    assert_eq!(d.advance(), DialogueStep::Line);
    assert_eq!(d.line_text(), "Buenas noches");
    d.set_localization(None);
}

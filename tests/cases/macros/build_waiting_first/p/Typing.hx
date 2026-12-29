package p;

@:build(Log.seen()) class Before {}
@:build(Log.seen()) class Child extends Typing {}
@:build(Log.typing()) class Typing {}
@:build(Log.seen()) class After {}

import a.One;
import a.Two;

@:build(Log.seen()) class First {}
@:build(Log.seen()) class Second extends First {}

@:build(Log.seen()) class Main {
	static function main() {
		new b.Late();
		trace(Log.show());
	}
}

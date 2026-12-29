package haxe;

import sys.thread.Thread;

/* Where haxe.MainLoop meets the threads. */
class EntryPoint {
	static final main = Thread.current();

	public static var threadCount(default, null):Int = 0;

	public static function wakeup() main.events.run(() -> {});
	public static function runInMainThread(f:Void->Void) main.events.run(f);
	/* The program does not end before the thread does. */
	public static function addThread(f:Void->Void) {
		threadCount++;
		main.events.promise();
		Thread.create(() -> {
			f();
			main.events.runPromised(() -> threadCount--);
		});
	}
	@:keep public static function run() main.events.loop();
}

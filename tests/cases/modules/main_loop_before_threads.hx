class Main {
	static function main() {
		var event:haxe.MainLoop.MainEvent = null, count = 0;
		event = haxe.MainLoop.add(function() {
			Sys.println("main " + count++);
			if (count == 1)
				event.stop();
		});
		haxe.MainLoop.addThread(function() {
			Sys.println("thread");
		});
	}
}

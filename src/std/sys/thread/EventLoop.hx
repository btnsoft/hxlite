package sys.thread;

import eval.vm.NativeThread;
import haxe.MainLoop;

enum NextEventTime {
	Now;
	Never;
	AnyTime(time:Null<Float>);
	At(time:Float);
}

private class Repeated {
	public var due:Float;
	public final every:Float;
	public final run:Void->Void;

	public function new(run:Void->Void, every:Float) {
		this.run = run;
		this.every = every;
		due = Sys.time() + every;
	}
}

abstract EventHandler(Repeated) from Repeated to Repeated {}

@:access(haxe.MainLoop)
class EventLoop {
	var pending:Array<Void->Void> = [];
	/* earliest first */
	var repeated:Array<Repeated> = [];
	/* what the round at work has not come to; events of haxe.MainLoop are looked up when it is their turn */
	var taken:Array<Void->Void> = [];
	var due:Array<Repeated> = [];
	var ticks:Null<Array<MainEvent>> = null;
	var cut = false;
	var promised = 0;
	var started = false;
	/* A cancelled timer keeps the eval loop alive until the next turn. */
	var closing = false;
	var notified = false;
	var handle:Null<eval.luv.Loop>;
	/* the loop of the main thread also runs the events of haxe.MainLoop */
	final outer:Bool;

	public function new():Void outer = @:privateAccess NativeThread.running() == null;

	public function repeat(event:Void->Void, intervalMs:Int):EventHandler {
		var r = new Repeated(event, intervalMs / 1000);
		schedule(r);
		notified = true;
		NativeThread.wake();
		return r;
	}
	function schedule(r:Repeated) {
		var i = 0;
		while (i < repeated.length && repeated[i].due <= r.due) i++;
		repeated.insert(i, r);
	}
	public function cancel(eventHandler:EventHandler):Void {
		if (repeated.remove(eventHandler)) closing = true;
		NativeThread.wake();
	}
	public function promise():Void {
		promised++;
		notified = true;
	}
	public function run(event:Void->Void):Void {
		pending.push(event);
		NativeThread.wake();
	}
	public function runPromised(event:Void->Void):Void {
		promised--;
		run(event);
	}

	public function progress():NextEventTime {
		idle();
		round(Sys.time());
		return expects() ? AnyTime(null) : Never;
	}
	public function wait(?timeout:Float):Bool {
		idle();
		var until = timeout == null ? Math.POSITIVE_INFINITY : Sys.time() + timeout;
		if (timeout == null && !expects()) return false;
		while (true) {
			var now = Sys.time();
			if (round(now) || now >= until) return expects() || timeout != null;
			NativeThread.park(Math.min(until, next()));
		}
	}
	public function loop():Void {
		idle();
		started = true;
		while (true) {
			round(Sys.time());
			if (!expects()) break;
			var at = next();
			if (at > Sys.time()) NativeThread.park(at);
		}
		started = false;
	}

	function idle() if (started) throw "Event loop already started";
	function expects():Bool return pending.length > 0 || repeated.length > 0 || promised > 0 || (outer && MainLoop.hasEvents());

	/* When something has to run even if no other thread adds an event. */
	function next():Float {
		if (pending.length > 0) return Math.NEGATIVE_INFINITY;
		var at = outer ? MainLoop.nextRun() : Math.POSITIVE_INFINITY;
		return repeated.length > 0 && repeated[0].due < at ? repeated[0].due : at;
	}
	/* Runs what is due now, or what a round that was cut off has left; events added on the way have to wait
	 * for the next round. */
	function round(now:Float, resume = false):Bool {
		if (!resume) {
			closing = false;
			notified = false;
			due = [for (r in repeated) if (r.due <= now) r];
			taken = pending;
			pending = [];
			ticks = null;
		}
		cut = true;
		var due = this.due, added = taken, ticks = this.ticks, ran = due.length > 0 || added.length > 0;
		while (added.length > 0) added.shift()();
		if (outer) {
			if (ticks == null) this.ticks = ticks = MainLoop.events.copy();
			while (ticks.length > 0) {
				var e = ticks.shift();
				if (e.nextRun > now) continue;
				ran = true;
				e.call();
			}
		}
		while (due.length > 0) {
			var r = due.shift();
			if (!repeated.remove(r)) continue;
			r.due += r.every;
			schedule(r);
			r.run();
		}
		cut = false;
		return ran;
	}

	/* One round for a host that has a loop of its own: when to come back, infinity for never. An event that
	 * throws ends the round, the others keep their turn. */
	@:keep static function pump():Float {
		var events = NativeThread.self().events;
		NativeThread.yield();
		events.round(Sys.time(), events.cut);
		return events.expects() ? events.next() : Math.POSITIVE_INFINITY;
	}
	/* Called by the machine once main has finished. */
	@:keep static function finish() {
		var events = NativeThread.self().events;
		/* nothing has made this thread wait so far: what is due comes before the first turn of threads started last */
		if (events.expects()) events.round(Sys.time());
		NativeThread.yield();
		events.loop();
	}
}

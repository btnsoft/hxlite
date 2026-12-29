package sys.thread;

/* Starts a thread when a task finds all of them busy; one that has nothing to do for long enough ends. */
class ElasticThreadPool implements IThreadPool {
	public var threadsCount(get, null):Int;
	public var maxThreadsCount:Int;
	public var isShutdown(get, never):Bool;

	final tasks = new Deque<Void->Void>();
	final wakeup = new Lock();
	final timeout:Float;
	var alive = 0;
	var free = 0;
	var closed = false;

	public function new(maxThreadsCount:Int, threadTimeout:Float = 60):Void {
		if (maxThreadsCount < 1) throw new ThreadPoolException("ElasticThreadPool needs maxThreadsCount to be at least 1.");
		this.maxThreadsCount = maxThreadsCount;
		timeout = threadTimeout;
	}
	function get_threadsCount():Int return alive;
	function get_isShutdown():Bool return closed;

	public function run(task:Void->Void):Void {
		if (closed) throw new ThreadPoolException("Task is rejected. Thread pool is shut down.");
		if (task == null) throw new ThreadPoolException("Task to run must not be null.");
		tasks.add(task);
		if (free > 0) free--;
		else if (alive < maxThreadsCount) {
			alive++;
			Thread.create(work);
		}
		wakeup.release();
	}
	function work() {
		try {
			while (true) {
				var task = tasks.pop(false);
				if (task != null) {
					task();
					continue;
				}
				if (closed) break;
				free++;
				var called = false, until = Sys.time() + timeout;
				while (!called && !closed && Sys.time() < until) called = wakeup.wait(until - Sys.time());
				if (free > 0) free--;
				if (!called && !closed) break;
			}
		} catch (e) {
			alive--;
			throw e;
		}
		alive--;
	}
	public function shutdown():Void {
		if (closed) return;
		closed = true;
		for (_ in 0...alive) wakeup.release();
	}
}

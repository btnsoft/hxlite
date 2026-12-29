package sys.thread;

class FixedThreadPool implements IThreadPool {
	public var threadsCount(get, null):Int;
	public var isShutdown(get, never):Bool;

	/* null tells one thread to end */
	final tasks = new Deque<Null<Void->Void>>();
	var closed = false;

	public function new(threadsCount:Int):Void {
		if (threadsCount < 1) throw new ThreadPoolException("FixedThreadPool needs threadsCount to be at least 1.");
		this.threadsCount = threadsCount;
		for (_ in 0...threadsCount) Thread.create(work);
	}
	function get_threadsCount():Int return threadsCount;
	function get_isShutdown():Bool return closed;

	/* A task that fails ends its thread, so another one takes the place. */
	function work() {
		try {
			var task;
			while ((task = tasks.pop(true)) != null) task();
		} catch (e) {
			Thread.create(work);
			throw e;
		}
	}
	public function run(task:Void->Void):Void {
		if (closed) throw new ThreadPoolException("Task is rejected. Thread pool is shut down.");
		if (task == null) throw new ThreadPoolException("Task to run must not be null.");
		tasks.add(task);
	}
	public function shutdown():Void {
		if (closed) return;
		closed = true;
		for (_ in 0...threadsCount) tasks.add(null);
	}
}

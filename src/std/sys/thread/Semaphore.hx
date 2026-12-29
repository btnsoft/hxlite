package sys.thread;

import eval.vm.NativeThread;

class Semaphore {
	var free:Int;

	public function new(value:Int):Void free = value;
	public function acquire():Void tryAcquire(Math.POSITIVE_INFINITY);
	public function tryAcquire(?timeout:Float):Bool {
		if (!NativeThread.waitFor(() -> free > 0, timeout == null ? 0 : timeout)) return false;
		free--;
		return true;
	}
	public function release():Void {
		free++;
		NativeThread.wake();
	}
}

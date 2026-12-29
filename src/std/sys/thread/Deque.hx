package sys.thread;

import eval.vm.NativeThread;

class Deque<T> {
	final items:Array<T> = [];

	public function new():Void {}
	public function add(i:T):Void {
		items.push(i);
		NativeThread.wake();
	}
	public function push(i:T):Void {
		items.unshift(i);
		NativeThread.wake();
	}
	public function pop(block:Bool):Null<T> {
		if (block) NativeThread.waitFor(() -> items.length > 0);
		return items.shift();
	}
}

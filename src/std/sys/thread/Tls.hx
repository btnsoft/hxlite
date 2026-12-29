package sys.thread;

import eval.vm.NativeThread;

class Tls<T> {
	public var value(get, set):T;

	final values = new Map<Int, T>();

	public function new():Void {}
	function get_value():T return values.get(NativeThread.self().id());
	function set_value(v:Dynamic):T {
		values.set(NativeThread.self().id(), v);
		return v;
	}
}

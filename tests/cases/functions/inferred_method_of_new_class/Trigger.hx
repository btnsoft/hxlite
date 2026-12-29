class Trigger<T> implements Listener<T> {
	public function new() {}

	public function handle(f:T->Void) {}

	public function trigger(v:T)
		Sys.println(v);
}

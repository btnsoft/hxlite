class Progress<T> extends Base<T> {
	var changed = null;

	public function new(done:Bool)
		super(if (done) Signal.dead() else changed = Signal.trigger(), () -> 1);

	public function go(v:T)
		changed.trigger(v);
}

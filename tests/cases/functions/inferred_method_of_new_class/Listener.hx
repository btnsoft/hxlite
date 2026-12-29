interface Listener<T> {
	function handle(f:T->Void):Void;
}

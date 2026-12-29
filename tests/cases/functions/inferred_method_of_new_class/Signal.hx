abstract Signal<T>(Listener<T>) from Listener<T> {
	public static function dead<T>():Signal<T>
		return null;

	public static function trigger<T>():Trigger<T>
		return new Trigger();
}

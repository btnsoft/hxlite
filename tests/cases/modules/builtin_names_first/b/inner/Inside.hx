package b.inner;

class Inside {
	static function nothing():Void {}

	public static function names():String {
		nothing();
		return [
			M.path((null : Item)),
			M.path((null : Int)),
			M.path((null : Iterator<Int>)),
			M.path((null : Array)),
			M.path(nothing())
		].join(" ");
	}
}

class Main {
	static var set = function(on:Bool) {
		var q:Int;
		if (on) q = 1 else q = 2;
		return q;
	};
	static var unset = function(on:Bool) {
		var q:Int;
		return q;
	};

	static function main() trace(set(true), unset(false));
}

class Main {
	static var good = function(v:Int) {
		static var kept = 40;
		return kept += v;
	};
	var bad = function(v:Int) {
		static var kept = v;
		return kept;
	};

	static function main() trace(good(1));
}

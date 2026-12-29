class Build {
	macro public static function run() {
		var c = macro class Made {
			macro public static function twice(e) return macro $e * 2;
			public static function plain(n:Int) return n + 10;
		};
		haxe.macro.Context.defineType(c);
		return macro null;
	}
}

class Main {
	static var haxe = {Log: {trace: function(n:Int, info:haxe.PosInfos) Sys.println(n)}};

	static function main() {
		trace("bad argument");
	}
}

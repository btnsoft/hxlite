@:nullSafety(Strict)
class Main {
	static function walk(?s:String, n:Int) {
		if (s != null) {
			var first:Int = s.length;
			for (i in 0...n) {
				var len:Int = s.length;
				s = null;
			}
		}
	}
	static function main() walk("a", 1);
}

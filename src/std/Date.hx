class Date {
	var t:Float;    /* seconds */

	static function local(t:Float, ?format:Bool):Array<Int>;
	static function utc(t:Float):Array<Int>;
	static function offset(t:Float):Int;
	static function make(y:Int, m:Int, d:Int, h:Int, mi:Int, s:Int):Float;

	public function new(year:Int, month:Int, day:Int, hour:Int, min:Int, sec:Int):Void t = make(year, month, day, hour, min, sec);
	public function getTime():Float return t * 1000;
	public function getHours():Int return local(t)[3];
	public function getMinutes():Int return local(t)[4];
	public function getSeconds():Int return local(t)[5];
	public function getFullYear():Int return local(t)[0];
	public function getMonth():Int return local(t)[1];
	public function getDate():Int return local(t)[2];
	public function getDay():Int return local(t)[6];
	public function getUTCHours():Int return utc(t)[3];
	public function getUTCMinutes():Int return utc(t)[4];
	public function getUTCSeconds():Int return utc(t)[5];
	public function getUTCFullYear():Int return utc(t)[0];
	public function getUTCMonth():Int return utc(t)[1];
	public function getUTCDate():Int return utc(t)[2];
	public function getUTCDay():Int return utc(t)[6];
	public function getTimezoneOffset():Int return offset(t);
	public function toString():String {
		var f = local(t, true);
		inline function two(i:Int) return StringTools.lpad(Std.string(i), "0", 2);
		var digits = Std.string(f[0]);
		var year = f[0] < 0 ? "-" + StringTools.lpad(digits.substr(1), "0", 4) : StringTools.lpad(digits, "0", 4);
		return year + "-" + two(f[1] + 1) + "-" + two(f[2]) + " " + two(f[3]) + ":" + two(f[4]) + ":" + two(f[5]);
	}
	public static function now():Date return fromTime(Math.ffloor(Sys.time()) * 1000);
	public static function fromTime(t:Float):Date {
		if ((t : Null<Float>) == null) throw "Null Access";
		var d:Date = Type.createEmptyInstance(Date);
		d.t = t / 1000;
		return d;
	}
	static final form = ~/^(\d\d:\d\d:\d\d|\d\d\d\d-\d\d-\d\d( \d\d:\d\d:\d\d)?)$/;
	public static function fromString(s:String):Date {
		if (s == null) throw "Null Access";
		if (!form.match(s)) throw "Invalid date format : " + s;
		inline function num(x:String) return Std.parseInt(x);
		switch s.length {
			case 8:
				var k = s.split(":");
				return fromTime(num(k[0]) * 3600000. + num(k[1]) * 60000. + num(k[2]) * 1000.);
			case 10:
				var k = s.split("-");
				return new Date(num(k[0]), num(k[1]) - 1, num(k[2]), 0, 0, 0);
			case 19:
				var k = s.split(" "), y = k[0].split("-"), h = k[1].split(":");
				return new Date(num(y[0]), num(y[1]) - 1, num(y[2]), num(h[0]), num(h[1]), num(h[2]));
			case _: throw "Invalid date format : " + s;
		}
	}
}

class DateTools {
	static var SHORT_DAYS = ["Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"];
	static var DAYS = ["Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"];
	static var SHORT_MONTHS = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];
	static var MONTHS = [
		"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"
	];
	static var LENGTHS = [31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31];

	static function token(d:Date, c:String):String {
		inline function pad(i:Int, ch = "0", n = 2) return StringTools.lpad(Std.string(i), ch, n);
		return switch c {
			case "%": "%";
			case "a": SHORT_DAYS[d.getDay()];
			case "A": DAYS[d.getDay()];
			case "b" | "h": SHORT_MONTHS[d.getMonth()];
			case "B": MONTHS[d.getMonth()];
			case "C": pad(Std.int(d.getFullYear() / 100));
			case "d": pad(d.getDate());
			case "D": format(d, "%m/%d/%y");
			case "e": Std.string(d.getDate());
			case "F": format(d, "%Y-%m-%d");
			case "H": pad(d.getHours());
			case "k": pad(d.getHours(), " ");
			case "I" | "l":
				var h = d.getHours() % 12;
				pad(h == 0 ? 12 : h, c == "I" ? "0" : " ");
			case "m": pad(d.getMonth() + 1);
			case "M": pad(d.getMinutes());
			case "n": "\n";
			case "p": d.getHours() > 11 ? "PM" : "AM";
			case "r": format(d, "%I:%M:%S %p");
			case "R": format(d, "%H:%M");
			case "s": Std.string(Std.int(d.getTime() / 1000));
			case "S": pad(d.getSeconds());
			case "t": "\t";
			case "T": format(d, "%H:%M:%S");
			case "u":
				var t = d.getDay();
				t == 0 ? "7" : Std.string(t);
			case "w": Std.string(d.getDay());
			case "y": pad(d.getFullYear() % 100);
			case "Y": Std.string(d.getFullYear());
			case _: throw new haxe.exceptions.NotImplementedException("Date.format %" + c + "- not implemented yet.", null,
				// PosInfos is part of the exception printed by eval 4.3.7.
				{fileName:"DateTools.hx", lineNumber:101, className:"DateTools", methodName:"__format_get"});
		}
	}
	public static function format(d:Date, f:String):String {
		var r = new StringBuf(), p = 0;
		while (true) {
			var np = f.indexOf("%", p);
			if (np < 0) break;
			r.addSub(f, p, np - p);
			r.add(token(d, f.substr(np + 1, 1)));
			p = np + 2;
		}
		r.addSub(f, p, f.length - p);
		return r.toString();
	}
	public static inline function delta(d:Date, t:Float):Date return Date.fromTime(d.getTime() + t);
	public static function getMonthDays(d:Date):Int {
		var m = d.getMonth(), y = d.getFullYear();
		if (m != 1) return LENGTHS[m];
		return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0 ? 29 : 28;
	}
	public static inline function seconds(n:Float):Float return n * 1000.0;
	public static inline function minutes(n:Float):Float return n * 60.0 * 1000.0;
	public static inline function hours(n:Float):Float return n * 60.0 * 60.0 * 1000.0;
	public static inline function days(n:Float):Float return n * 24.0 * 60.0 * 60.0 * 1000.0;
	public static function parse(t:Float) {
		var s = t / 1000, m = s / 60, h = m / 60;
		return {ms: t % 1000, seconds: Std.int(s % 60), minutes: Std.int(m % 60), hours: Std.int(h % 24), days: Std.int(h / 24)};
	}
	public static function make(o:{ms:Float, seconds:Int, minutes:Int, hours:Int, days:Int}):Float
		return o.ms + 1000.0 * (o.seconds + 60.0 * (o.minutes + 60.0 * (o.hours + 24.0 * o.days)));
}

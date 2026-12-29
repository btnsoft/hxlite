package sys.net;

/* Dotted addresses work; looking a name up needs a network interface that ISO C does not have. */
class Host {
	public var host(default, null):String;
	public var ip(default, null):Int;

	public function new(name:String):Void {
		host = name;
		var parts = ~/^\d+\.\d+\.\d+\.\d+$/.match(name) ? [for (x in name.split(".")) Std.parseInt(x)] : name == "localhost" ? [127, 0, 0, 1] : missing();
		ip = 0;
		for (i in 0...4) ip |= parts[i] << (24 - 8 * i);
	}
	public function toString():String return [for (i in 0...4) (ip >>> (24 - 8 * i)) & 255].join(".");
	public function reverse():String return missing();
	public static function localhost():String return missing();
	private static function missing():Dynamic throw "UNSUPPORTED: sys.net.Host needs more than the standard C library";
}

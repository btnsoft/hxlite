package sys.net;

class Address {
	public var host:Int = 0;
	public var port:Int = 0;

	public function new() {}
	public function getHost() {
		var h = new Host("127.0.0.1");
		@:privateAccess h.ip = host;
		return h;
	}
	public function compare(a:Address) {
		var hosts = a.host - host;
		return hosts != 0 ? hosts : a.port - port;
	}
	public function clone() {
		var c = new Address();
		c.host = host;
		c.port = port;
		return c;
	}
}

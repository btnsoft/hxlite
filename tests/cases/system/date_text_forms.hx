class Main {
	static function main() {
		for (s in ["2020/01/02", "2020-1-2", "2020-01-02T03:04:05", "aa:bb:cc", "2020-01-02 03-04-05", "2020-01-02 03:04:05", "2020-01-02", "03:04:05", "", "x"])
			trace(try "" + Date.fromString(s).toString().length catch (e) "EXC " + e.message);
		trace(Date.fromTime(-500).getUTCSeconds(), Date.fromTime(-1500).getUTCSeconds());
		trace(Date.fromTime(-62135596800000.).toString().length);
	}
}

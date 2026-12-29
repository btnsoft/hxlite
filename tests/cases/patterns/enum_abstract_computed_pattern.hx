enum abstract F(Int) to Int {
	var A = 1;
	var B = 2;
	var AB = A | B;
}
class Main {
	static function main() {
		trace(switch (F.A) {
			case AB: 1;
			case _: 2;
		});
	}
}

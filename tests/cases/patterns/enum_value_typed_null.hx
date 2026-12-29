enum abstract EA(Int) {
	var Z = 1;
	var A = (Z : EA);
	var B = ((null : EA));
}
class Main {
	static function main() trace(EA.A);
}

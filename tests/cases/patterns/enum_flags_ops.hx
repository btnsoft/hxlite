import haxe.EnumFlags;
enum Fl { P; Q; R; }
class Main { static function main() { var f = new EnumFlags<Fl>(); f.set(P); f.set(R); var g = new EnumFlags<Fl>(3); trace((f | g).toInt(), (f & g).toInt(), (f ^ g).toInt()); var h:EnumFlags<Fl> = Q; trace(h.toInt(), h.has(Q), (h | R).toInt()); } }

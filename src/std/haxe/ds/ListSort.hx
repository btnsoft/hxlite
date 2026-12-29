package haxe.ds;

/* Merge sort that only changes the links. Equal elements keep their order; the first element of a
 * doubly linked list points back at the last one. */
class ListSort {
	public static inline function sort<T:{prev:T, next:T}>(list:T, cmp:T->T->Int):T {
		var first = sortSingleLinked(list, cmp), before = null, at = first;
		while (at != null) {
			at.prev = before;
			before = at;
			at = at.next;
		}
		if (first != null) first.prev = before;
		return first;
	}
	public static inline function sortSingleLinked<T:{next:T}>(list:T, cmp:T->T->Int):T {
		var run = 1, merges = 2;
		while (list != null && merges > 1) {
			/* one pass joins neighbouring runs */
			var rest = list, last = null;
			list = null;
			merges = 0;
			while (rest != null) {
				merges++;
				var a = rest, na = 0, b = rest, nb = run;
				while (na < run && b != null) {
					b = b.next;
					na++;
				}
				while (na > 0 || (nb > 0 && b != null)) {
					var e;
					if (na > 0 && (nb == 0 || b == null || cmp(a, b) <= 0)) {
						e = a;
						a = a.next;
						na--;
					} else {
						e = b;
						b = b.next;
						nb--;
					}
					if (last == null) list = e;
					else last.next = e;
					last = e;
				}
				rest = b;
			}
			last.next = null;
			run *= 2;
		}
		return list;
	}
}

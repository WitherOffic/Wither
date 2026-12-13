.pragma library

const groups = [
  [
    [
      "🙂",
      "Улыбка",
      "Smile"
    ],
    [
      "😀",
      "Радость",
      "Grinning"
    ],
    [
      "😂",
      "Смех до слёз",
      "Tears of joy"
    ],
    [
      "🤣",
      "Катаюсь от смеха",
      "Rolling with laughter"
    ],
    [
      "😊",
      "Тёплая улыбка",
      "Warm smile"
    ],
    [
      "😉",
      "Подмигивание",
      "Wink"
    ],
    [
      "😍",
      "Влюблённый",
      "Heart eyes"
    ],
    [
      "😎",
      "В очках",
      "Sunglasses"
    ],
    [
      "🤔",
      "Задумался",
      "Thinking"
    ],
    [
      "😮",
      "Удивление",
      "Surprise"
    ],
    [
      "😢",
      "Слеза",
      "Sad"
    ],
    [
      "😭",
      "Плач",
      "Crying"
    ],
    [
      "😅",
      "Облегчение",
      "Nervous smile"
    ],
    [
      "😴",
      "Спящий",
      "Sleeping"
    ]
  ],
  [
    [
      "👍",
      "Лайк",
      "Thumbs up"
    ],
    [
      "👎",
      "Не нравится",
      "Thumbs down"
    ],
    [
      "👋",
      "Привет",
      "Wave"
    ],
    [
      "👏",
      "Аплодисменты",
      "Applause"
    ],
    [
      "🙌",
      "Ура",
      "Hands up"
    ],
    [
      "🙏",
      "Спасибо",
      "Thanks"
    ],
    [
      "🤝",
      "Рукопожатие",
      "Handshake"
    ],
    [
      "💪",
      "Сила",
      "Strong"
    ],
    [
      "❤️",
      "Красное сердце",
      "Red heart"
    ],
    [
      "💜",
      "Фиолетовое сердце",
      "Purple heart"
    ],
    [
      "💔",
      "Разбитое сердце",
      "Broken heart"
    ],
    [
      "🔥",
      "Огонь",
      "Fire"
    ],
    [
      "🎉",
      "Праздник",
      "Celebration"
    ],
    [
      "✨",
      "Искры",
      "Sparkles"
    ]
  ],
  [
    [
      "🎮",
      "Геймпад",
      "Controller"
    ],
    [
      "⛏️",
      "Кирка",
      "Pickaxe"
    ],
    [
      "🎯",
      "Мишень",
      "Target"
    ],
    [
      "🏆",
      "Кубок",
      "Trophy"
    ],
    [
      "💎",
      "Алмаз",
      "Gem"
    ],
    [
      "🚀",
      "Ракета",
      "Rocket"
    ],
    [
      "👀",
      "Глаза",
      "Eyes"
    ],
    [
      "💯",
      "Сто процентов",
      "Hundred points"
    ],
    [
      "✅",
      "Готово",
      "Check mark"
    ],
    [
      "❌",
      "Крестик",
      "Cross mark"
    ],
    [
      "⚠️",
      "Предупреждение",
      "Warning"
    ],
    [
      "☀️",
      "Солнце",
      "Sun"
    ],
    [
      "🌙",
      "Луна",
      "Moon"
    ],
    [
      "🎁",
      "Подарок",
      "Gift"
    ]
  ]
]
const labels = [["Лица","Faces"],["Жесты и реакции","Gestures and reactions"],["Игра и символы","Games and symbols"]]
const icons = {"🙂": "1f642.png", "😀": "1f600.png", "😂": "1f602.png", "🤣": "1f923.png", "😊": "1f60a.png", "😉": "1f609.png", "😍": "1f60d.png", "😎": "1f60e.png", "🤔": "1f914.png", "😮": "1f62e.png", "😢": "1f622.png", "😭": "1f62d.png", "😅": "1f605.png", "😴": "1f634.png", "👍": "1f44d.png", "👎": "1f44e.png", "👋": "1f44b.png", "👏": "1f44f.png", "🙌": "1f64c.png", "🙏": "1f64f.png", "🤝": "1f91d.png", "💪": "1f4aa.png", "❤️": "2764.png", "💜": "1f49c.png", "💔": "1f494.png", "🔥": "1f525.png", "🎉": "1f389.png", "✨": "2728.png", "🎮": "1f3ae.png", "⛏️": "26cf.png", "🎯": "1f3af.png", "🏆": "1f3c6.png", "💎": "1f48e.png", "🚀": "1f680.png", "👀": "1f440.png", "💯": "1f4af.png", "✅": "2705.png", "❌": "274c.png", "⚠️": "26a0.png", "☀️": "2600.png", "🌙": "1f319.png", "🎁": "1f381.png"}
function art(value) { return icons[value] || "" }
function escape(text) {
    return text.replace(/&/g,"&amp;").replace(/</g,"&lt;").replace(/>/g,"&gt;").replace(/"/g,"&quot;")
        .replace(/\r\n|\n|\r/g,"<br/>").replace(/ {2,}/g,run=>" " + "&nbsp;".repeat(run.length-1))
}
function unitAt(text,index) {
    const n=text.codePointAt(index)
    return { n:n, size:n>0xffff ? 2 : 1 }
}
function follows(n) {
    return n>=0xfe00 && n<=0xfe0f || n>=0x1f3fb && n<=0x1f3ff ||
        n>=0xe0020 && n<=0xe007f || n>=0x0300 && n<=0x036f || n===0x20e3
}
function regional(n) { return n>=0x1f1e6 && n<=0x1f1ff }
function decorated(text,base) {
    if (!text || !/[\uD800-\uDBFF\uFE0F]/.test(text)) return null
    let pos=0, plainFrom=0, result="", used=false
    while (pos<text.length) {
        const first=pos
        const baseUnit=unitAt(text,pos)
        pos+=baseUnit.size
        for (let joins=regional(baseUnit.n) ? 1 : 0; pos<text.length;) {
            const next=unitAt(text,pos)
            if (follows(next.n)) pos+=next.size
            else if (joins && regional(next.n)) { pos+=next.size; joins=0 }
            else if (next.n===0x200d && pos+1<text.length) pos+=1+unitAt(text,pos+1).size
            else break
        }
        const file=art(text.slice(first,pos))
        if (!file) continue
        result+=escape(text.slice(plainFrom,first))+'<img src="'+base+file+'" width="16" height="16" align="middle"/>'
        used=true
        plainFrom=pos
    }
    return used ? result+escape(text.slice(plainFrom)) : null
}
function replacement(draft,start,end,value,limit) {
    if (!art(value) || start<0 || end<start || end>draft.length ||
            draft.length-(end-start)+value.length>limit) return null
    return draft.slice(0,start)+value+draft.slice(end)
}
function truncate(text,limit) {
    let n=limit
    if (text.length<=limit) return text
    if (n>0 && /[\uD800-\uDBFF]/.test(text.charAt(n-1)) && /[\uDC00-\uDFFF]/.test(text.charAt(n))) --n
    return text.slice(0,n)
}

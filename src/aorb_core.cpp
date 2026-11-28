/*
    A_or_B core library — implementation.
    SPDX-License-Identifier: GPL-3.0

    关卡数据全部编译在本库里：剧情正文、选项文字、跳转目标都是 C++ 表，
    运行时不读任何外部文件。改剧情 = 改下面的关卡表 + 重新编译。

    存档仍然写 JSON（data/save.json），因为那是运行期数据，不是关卡内容。

    实现注意：
      1. kScenes 是静态数组，索引里存的是指向数组元素的指针，进程内永久有效。
      2. 所有返回 const char* 的接口，若内容需要拼接，先存进 g.bufXxx 再返回，
         否则返回临时串的悬空指针。
*/
#define AORB_CORE_EXPORTS
#include "aorb_core.h"
#include "aorb_log.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>
#include "json.hpp"

namespace {

using json = nlohmann::json;

// ============================================================
//  关卡表
//
//  想加一关：在下面加一个正文数组 + 一个选项数组，再往 kScenes 里加一行。
//  想改剧情：直接改字符串，不用碰其它任何文件。
// ============================================================

struct Choice {
    const char* key;      // 单个大写字母
    const char* text;
    const char* target;   // 目标关卡 id
};

struct Scene {
    const char* id;
    int         type;         // 1 教学 / 2 普通 / 3 彩蛋 / 4 结局
    int         level;        // 真实关号，结局关填 0
    int         fakeLevel;    // 覆盖关号，0 = 不覆盖
    const char* fakeLevel2;   // 关号后缀，nullptr = 无
    const char* title;
    const char* const* content;
    int         contentCount;
    const Choice* choices;    // 结局关填 nullptr
    int         choiceCount;
};

// 数组长度即正文行数 / 选项数，避免手写 count 与内容对不上
template <typename T, size_t N>
constexpr int countOf(const T (&)[N]) {
    return static_cast<int>(N);
}

/* ---------------- 第 1 关 ---------------- */
static const char* const kElev1Content[] = {
    "伴随着如同濒死野兽般低沉的机械轰鸣，气动阀门在你身后合上。",
    "你睁开眼。",
    "",
    "四周是狭窄到令人窒息的金属舱壁，锈迹在灯下泛着暗红。空气里弥漫着过载电路特有的臭氧味，以及某种令人作呕的机油腥气。",
    "头顶那盏灯在闪。一下，又一下，像一颗正在衰竭的心跳。",
    "",
    "面前是一块泛着微光的生物识别面板。它不像按键，更像某种活体组织的嵌合体，表面还在缓慢地蠕动。",
    "上面只有两个选项：A，与 B。",
    "没有楼层数字。没有开门键。没有警铃。",
    "",
    "你不记得自己是怎么来到这里的。",
    "或者更准确地说——你的记忆，正在被这台机器强行抽离。",
    "",
    "你只来得及抓住最后一个念头：",
    "选一个。",
};
static const Choice kElev1Choices[] = {
    { "A", "按 A", "park_1" },
    { "B", "按 B", "roof_1" },
};

/* ---------------- 第 2 关 ---------------- */
static const char* const kPark1Content[] = {
    "门开了。",
    "",
    "迎接你的不是走廊，而是一片巨大的、被日光灯切成条状的地下空间。",
    "灯管坏了一半，剩下的在嗡嗡响，把水泥地照成一种病人的脸色。",
    "柱子上刷着「B3」，油漆剥落，露出底下另一层更旧的编号——B4。",
    "",
    "远处停着一辆车，车灯亮着，发动机没熄，排气管还在吐白烟。",
    "排气声很稳，像一头被驯服的兽在原地呼吸。",
    "",
    "地面是干的。可那白烟起得不太对劲——它不往上飘，而是贴着地面，朝你的方向流过来。",
    "",
    "没有别人。",
    "只有那辆空着的车，和一地正在靠近你的雾。",
};
static const Choice kPark1Choices[] = {
    { "A", "上车",           "car_2"   },
    { "B", "往深处走",       "ease_1"  },
    { "C", "找一扇能开的门", "stair_2" },
};

/* ---------------- 第 2 关：屋顶分支 ---------------- */
static const char* const kRoof1Content[] = {
    "门开了。",
    "",
    "风灌进来，带着雨的味道，还有铁锈味。",
    "城市的灯在脚下铺开，一直铺到看不见的地方，像一块烧穿了底板的电路板。",
    "",
    "天台边缘站着一个人，背对着你。",
    "他不动。风把他的衣角吹得很响，一下，一下，像有人在很远的地方抽鞭子。",
    "",
    "你喊了一声。",
    "",
    "他没回头。",
    "但你脚边的积水，忽然朝着他的方向荡开一圈涟漪。",
    "",
    "——他听见了。他只是在等。",
};
static const Choice kRoof1Choices[] = {
    { "A", "走过去",       "face_2" },
    { "B", "退回电梯",     "elev_1" },
    { "C", "喊第二遍",     "end_loop" },
};

/* ---------------- 彩蛋关（显示为「第1关?」） ---------------- */
static const char* const kEase1Content[] = {
    "你往停车场深处走。",
    "",
    "灯越来越稀，走到最后完全黑了。你只能听见自己的脚步，和另一种更慢的、不属于你的脚步。",
    "你摸到一扇门，推开——",
    "",
    "是你醒来时的那部电梯。",
    "",
    "舱壁上的锈迹还在原来的位置。头顶的灯还在以同样的频率衰竭。",
    "只有一处不同。",
    "面板上，A 和 B 中间，多了一个没有标记的按钮。",
    "",
    "它是温的。",
};
static const Choice kEase1Choices[] = {
    { "A", "按 A",      "park_1" },
    { "B", "按 B",      "roof_1" },
    { "C", "按 ???",    "end_elev" },
    { "D", "退回停车场", "park_1" },
};

/* ---------------- 结局：开到尽头 ---------------- */
static const char* const kEndCarContent[] = {
    "你把油门踩到底。",
    "",
    "那道光终于不再后退了。",
    "它迎上来，先是铺满挡风玻璃，然后铺满车厢，最后铺满你的眼皮。",
    "没有撞击。甚至没有一点颠簸——像车被谁从地上轻轻端走了。",
    "",
    "你松开方向盘，手心里全是汗。",
    "你赢了。你走到了这段路的尽头，你出了那扇门。",
    "",
    "然后你听见引擎在响。",
    "在你身后。",
    "很稳，一下，一下，像一头被驯服的兽在原地呼吸。",
    "",
    "你回过头。",
    "B3 的水泥地上停着一辆车，车灯亮着，排气管吐着白烟。",
    "驾驶座上坐着一个人，正盯着后视镜看，眉头皱着，像在为什么事犹豫。",
    "",
    "你认得那件外套。",
    "你也记得，自己刚才就是那个姿势。",
    "",
    "你想喊他下车。",
    "可你发不出声音——你在冒烟。",
    "你正从一根排气管里，贴着地面，朝他流过去。",
};

/* ---------------- 结局：推下去 ---------------- */
static const char* const kEndFaceContent[] = {
    "你伸手推他。",
    "",
    "他没有抵抗。",
    "他甚至顺着你的力道往前倒，倒得很配合，像等的就是这个动作。",
    "翻过栏杆的那一瞬间，他脸上是松开的表情——你花了很久才想起那叫什么。",
    "那叫解脱。",
    "",
    "你扑到栏杆边上往下看。",
    "下面没有街道，没有地面。",
    "下面是那部电梯的内部，从天花板往下拍的角度。",
    "他正从电梯里走出来，抬眼朝你笑了一下，很轻，然后门合上了。",
    "",
    "你想喊他。",
    "你喊不出。",
    "你这才发现自己一直没离开过这块地方——你只是换了一个位置站着。",
    "",
    "风把你的衣角吹得很响。一下，一下，像有人在很远的地方抽鞭子。",
    "很久以后，身后那扇门被推开，有人喊了一声。",
    "",
    "你没有回头。",
    "你只是在等。",
};

/* ---------------- 结局：电梯 ---------------- */
static const char* const kEndElevContent[] = {
    "你按下了那个没有标记的按钮。",
    "",
    "按钮陷下去的时候，有一点软，像按在某种活的东西上。",
    "电梯开始震动。",
    "灯闪了几下，灭了。",
    "",
    "黑暗里，有什么东西从天花板上缓缓垂下来。",
    "它没有碰你。它只是在你的耳边，用你自己的声音说：",
    "「欢迎回来。」",
    "",
    "稍后，电梯猛然下坠。",
    "你尖叫着，眼前一片黑。",
    "",
    "然后，什么都没有了。",
    "只剩下那盏灯，还在闪。一下，又一下。",
};

/* ---------------- 第 3 关：消防门 ---------------- */
static const char* const kStair2Content[] = {
    "你没有上车，也没有往深处走。",
    "你在柱子的背面找到一扇消防门，推开。",
    "",
    "门后是一段楼梯，往上，也往下。",
    "墙上刷着编号：B3。往下几级，是 B2。再往下，B1。",
    "B1 的底下，本该是地面。",
    "可台阶还在往下走。",
    "",
    "你一层一层数下去。数到 B7，停住了。",
    "那些字不是刷上去的。",
    "是用指甲一笔一笔刻出来的，深浅不一，有些笔画的沟里还嵌着暗色的痕。",
    "",
    "你伸手去摸最后一行，指腹传回来一点温度。",
    "刻痕是新的。",
    "这一行比前面所有都用力：",
    "「别再往下数了。」",
};
static const Choice kStair2Choices[] = {
    { "A", "继续往下",       "b4_3"    },
    { "B", "推门回停车场",   "park_1"  },
    { "C", "推开侧面标着「机房」的门", "end_door" },
};

/* ---------------- 第 3 关：还热着的座椅 ---------------- */
static const char* const kCar2Content[] = {
    "你拉开车门，坐进去。",
    "",
    "座椅是热的。",
    "不是皮革被灯烤出来的那种热，是有人刚刚离开、形状还没塌下去的那种热。",
    "副驾的安全带扣上留着一枚新鲜指纹，扣舌压出一道还没复原的凹痕。",
    "",
    "中控台上扣着一张照片，面朝下，不敢给你看似的。",
    "仪表盘自己亮起来，里程表的数字跳了一下，又停住。",
    "收音机也响了。里面没有音乐，只有一盏灯在闪的声音——一下，又一下。",
    "",
    "你听了很久才敢确认。",
    "那个频率，和你头顶那盏灯，一模一样。",
};
static const Choice kCar2Choices[] = {
    { "A", "挂挡，发动",       "drive_3" },
    { "B", "把那张照片翻过来", "note_4"  },
    { "C", "下车，去找消防门", "stair_2" },
};

/* ---------------- 第 3 关：开口的人 ---------------- */
static const char* const kFace2Content[] = {
    "你走过去。",
    "",
    "离他还剩五步的时候，他开口了，声音被风削得很薄：",
    "「你别过来。」",
    "",
    "那不是威胁。",
    "那是求你。",
    "",
    "他把手里的东西攥得更紧，指节发白。你看清那是一枚钥匙，边缘磨得发亮，"
    "像被同一个人往同一个锁孔里插过上千次。",
    "",
    "「你上一次问我的时候，」他说，「我告诉过你别接。」",
    "",
    "你想不起来自己什么时候来过。",
    "但你低头看见，脚边的积水里映着两个人。",
    "其中一个，还站在那部电梯里。",
};
static const Choice kFace2Choices[] = {
    { "A", "回答他：A",       "end_loop" },
    { "B", "先问他是谁",      "key_3"    },
    { "C", "伸手推他",        "end_face" },
};

/* ---------------- 第 4 关：那道光始终在前面 ---------------- */
static const char* const kDrive3Content[] = {
    "你踩下油门。",
    "",
    "车速表的指针在爬。可出口那道白光，始终和你的车头隔着一段不变的距离，"
    "不远一寸，也不近一寸。",
    "车灯只能照亮前面十几米，再往外是纯的黑。你不是在路上开，"
    "你是在一片没有底的东西上开。",
    "",
    "白烟从排气管出来，被甩在车后。",
    "只有后视镜里的烟是往前爬的。",
    "",
    "后视镜里，那部电梯正在变小。",
    "你终于看清：电梯门一直没有合严，门缝里扶着一只手。",
    "那只手的腕子上，有一道疤。",
    "位置和形状，和你自己的一模一样。",
};
static const Choice kDrive3Choices[] = {
    { "A", "踩死油门，撞进那道光", "end_car"  },
    { "B", "打方向，去追往前爬的烟", "end_below" },
    { "C", "停车，翻那张照片",     "note_4"   },
};

/* ---------------- 第 4 关：钥匙 ---------------- */
static const char* const kKey3Content[] = {
    "你没有接。你先问他是谁。",
    "",
    "他把那枚钥匙托在掌心里，摊开给你看。",
    "「你早上的时候，还是我。」",
    "",
    "风忽然停了。",
    "停得很干净，像有人顺手把声音也一起关了。",
    "他转过身来，逆着脚下那片城市的灯，你看不清他的脸，"
    "只看清他在笑，笑得很小心，像怕惊动什么。",
    "",
    "「这栋楼没有顶。」他说，「你每次以为到了顶，那只是它让你看见的一层。」",
    "「钥匙只能开一次。开完了，就得有人留下来当这扇门。」",
    "",
    "他把钥匙又往前递了递。",
    "「你上一次，也是这么犹豫的。」",
};
static const Choice kKey3Choices[] = {
    { "A", "接过钥匙",           "end_door" },
    { "B", "问他你究竟选过什么", "end_loop" },
    { "C", "后退，转身往下跑",   "b4_3"     },
};

/* ---------------- 第 4 关：刻痕 ---------------- */
static const char* const kB43Content[] = {
    "你转身就跑，一路往下。",
    "",
    "台阶在黑暗里无穷无尽。你数着，B7、B8、B9，数到二十几级的时候，"
    "指尖撞到一扇门。",
    "门虚掩着，缝里透出一线光。一闪，一灭。",
    "",
    "你推门进去。",
    "这是一间比电梯还小的屋子，四面墙刻满了数字，每一遍都从 B3 开始往下数，"
    "密密麻麻，深浅不一，像一场没完没了的计数。",
    "",
    "只有一处不一样。",
    "最里面的墙上，字迹是新的，粉末还没落定：",
    "「如果你读到这句，说明这次你也没撑住。下一遍，记得先找烟。」",
    "",
    "你低头。",
    "角落里正有一片烟贴着地面漫进来，不快，也不打算躲你。",
};
static const Choice kB43Choices[] = {
    { "A", "顺着烟往更暗处走", "nest_5"  },
    { "B", "先去看口袋里那张照片", "note_4" },
    { "C", "退回楼梯",         "stair_2" },
};

/* ---------------- 第 4 关：照片背面 ---------------- */
static const char* const kNote4Content[] = {
    "你把照片翻过来。",
    "",
    "照片上是一部电梯：金属舱壁，锈迹在灯下泛着暗红。",
    "取景的角度不太对——是从电梯内部、从天花板往下拍的。",
    "",
    "画面里有一个人，背对镜头，站在识别面板前，一只手抬起来，快要贴上去。",
    "那件衣服你认得。",
    "现在它正穿在你自己身上。",
    "",
    "背面有一行铅笔字，被反复描过很多遍，笔画边缘都起了毛："
    "「第 41 次。这次他选了 A。」",
    "",
    "你把照片翻转，想看看还有没有别的信息。",
    "第二行字出现在刚才还空白的地方。",
    "墨是湿的。",
    "「别数了。你在数它的时候，它也在数你。」",
};
static const Choice kNote4Choices[] = {
    { "A", "拿着照片去找天台那个人", "key_3"    },
    { "B", "回车上，发动",           "drive_3"  },
    { "C", "开口问它「你是谁」",     "end_loop" },
};

/* ---------------- 第 5 关：窝 ---------------- */
static const char* const kNest5Content[] = {
    "你顺着烟往前走。",
    "",
    "黑暗到头，是一处比 B4 更低的空间。",
    "地面是干的。只有一块圆形的湿痕，边缘整齐，像有什么东西常年蹲坐在同一个位置。",
    "湿痕周围散落着东西：几十枚同样磨得发亮的钥匙，一片一片被揭下来的、刻着数字的墙皮，"
    "还是一件外套。",
    "",
    "那件外套是你的。",
    "袖口的磨损和你的动作对得上，口袋里还留着你坐过的温度。",
    "",
    "你不是发现了它的窝。",
    "你是发现了你的。",
    "",
    "头顶那盏灯在这里闪得很慢，慢到你能听见它每一次亮起之前，那一下极轻的吸气。",
    "然后，在你身后，在门的方向，有人用你自己的声音，很客气地问：",
    "「回来了？这次选了什么？」",
};
static const Choice kNest5Choices[] = {
    { "A", "不回身，往烟里去", "end_below" },
    { "B", "退回楼梯",         "stair_2"   },
    { "C", "回答他",           "end_loop"  },
};

/* ---------------- 结局：门 ---------------- */
static const char* const kEndDoorContent[] = {
    "你推开了那扇标着「机房」的门。",
    "",
    "里面没有机器。",
    "只有一部电梯，从天花板上倒着垂下来。门开着，灯在闪。",
    "",
    "你忽然看懂了这栋楼。",
    "它没有楼层。它只有一层，反复地叠着自己。你走过的停车场、天台、楼梯，"
    "都是这一层翻过来给你看的不同一面。",
    "",
    "你走了进去。",
    "舱壁是温的。",
    "",
    "门合上。面板亮起来，表面缓慢地蠕动，像一块不肯死透的组织。",
    "上面只有两个选项：A，与 B。",
    "没有楼层数字。没有开门键。没有警铃。",
    "",
    "你不记得自己是怎么来到这里的。",
    "或者更准确地说——你的记忆，正在被这台机器强行抽离。",
    "你只来得及抓住最后一个念头：",
    "选一个。",
};

/* ---------------- 结局：之下 ---------------- */
static const char* const kEndBelowContent[] = {
    "你朝烟走过去。",
    "",
    "这一次它不躲了。",
    "它围上来，贴着你的脚踝、膝盖、胸口，像水一样往上长，长得很有耐心。",
    "你终于闻清了那股味道。",
    "是你自己。",
    "",
    "烟里有灯。一下，又一下。",
    "你想明白了一件事，可惜已经晚了：",
    "烟不是从排气管出来的。烟是从你身上出去的那部分，还没走远。",
    "",
    "最后你听见的，是很远、很高的地方，有人推开了一扇门。",
    "那人的脚步很急，一路往下，开始数台阶。",
    "数到 B7，停住了。",
    "",
    "你想喊他别再往下数。",
    "可你已经发不出人的声音了。",
    "你只能贴着他的脚边，往前流。",
};

/* ---------------- 结局：第 42 次 ---------------- */
static const char* const kEndLoopContent[] = {
    "你开了口。",
    "",
    "那个字母说出口的瞬间，风回来了。",
    "他点点头，不意外，也不难过，把钥匙塞进你手里，然后往栏杆外面迈出去。",
    "你扑过去，只抓到一片被风灌满的衣服。",
    "",
    "积水里的倒影，现在只剩一个人了。",
    "",
    "你走到他站过的位置往下看。",
    "下面不是地面，也不是街道。",
    "下面是这部电梯的内部，从天花板往下拍的角度。",
    "",
    "电梯里，有一个人刚刚睁开眼睛，正伸手去按面板。",
    "他的腕子上有一道疤。",
    "",
    "你在上面，用你自己的声音，很客气地问：",
    "「回来了？这次选了什么？」",
};

/* ---------------- 全部关卡 ---------------- */
// 两条主线（地下线与屋顶线）在第 3 关之后互相打通，同一关号可能出现在
// 互斥的分支上：关号表示的是「你走到多深」，不是「你玩过几关」。
static const Scene kScenes[] = {
    /* 入口 */
    { "elev_1",   1,  1, 0, nullptr, "只有两个按钮",     kElev1Content,   countOf(kElev1Content),   kElev1Choices,  countOf(kElev1Choices) },
    /* 第 2 关：两个分支 */
    { "park_1",   2,  2, 0, nullptr, "地下三层",         kPark1Content,   countOf(kPark1Content),   kPark1Choices,  countOf(kPark1Choices) },
    { "roof_1",   2,  2, 0, nullptr, "顶楼",             kRoof1Content,   countOf(kRoof1Content),   kRoof1Choices,  countOf(kRoof1Choices) },
    /* 第 3 关 */
    { "car_2",    2,  3, 0, nullptr, "还热着的座椅",     kCar2Content,    countOf(kCar2Content),    kCar2Choices,   countOf(kCar2Choices) },
    { "face_2",   2,  3, 0, nullptr, "开口的人",         kFace2Content,   countOf(kFace2Content),   kFace2Choices,  countOf(kFace2Choices) },
    { "stair_2",  2,  3, 0, nullptr, "消防门",           kStair2Content,  countOf(kStair2Content),  kStair2Choices, countOf(kStair2Choices) },
    /* 第 4 关 */
    { "drive_3",  2,  4, 0, nullptr, "那道光始终在前面", kDrive3Content,  countOf(kDrive3Content),  kDrive3Choices, countOf(kDrive3Choices) },
    { "key_3",    2,  4, 0, nullptr, "钥匙",             kKey3Content,    countOf(kKey3Content),    kKey3Choices,   countOf(kKey3Choices) },
    { "b4_3",     2,  4, 0, nullptr, "刻痕",             kB43Content,     countOf(kB43Content),     kB43Choices,    countOf(kB43Choices) },
    { "note_4",   2,  4, 0, nullptr, "照片背面",         kNote4Content,   countOf(kNote4Content),   kNote4Choices,  countOf(kNote4Choices) },
    /* 第 5 关 */
    { "nest_5",   2,  5, 0, nullptr, "窝",               kNest5Content,   countOf(kNest5Content),   kNest5Choices,  countOf(kNest5Choices) },
    /* 彩蛋关 */
    { "ease_1",   3, -1, 1, "?",     "第三个按钮",       kEase1Content,   countOf(kEase1Content),   kEase1Choices,  countOf(kEase1Choices) },
    /* 结局 */
    { "end_car",  4,  0, 0, nullptr, "开到尽头",         kEndCarContent,  countOf(kEndCarContent),  nullptr,        0 },
    { "end_face", 4,  0, 0, nullptr, "换岗",             kEndFaceContent, countOf(kEndFaceContent), nullptr,        0 },
    { "end_elev", 4,  0, 0, nullptr, "电梯",             kEndElevContent, countOf(kEndElevContent), nullptr,        0 },
    { "end_door", 4,  0, 0, nullptr, "门",               kEndDoorContent, countOf(kEndDoorContent), nullptr,        0 },
    { "end_below",4,  0, 0, nullptr, "之下",             kEndBelowContent,countOf(kEndBelowContent),nullptr,        0 },
    { "end_loop", 4,  0, 0, nullptr, "第 42 次",         kEndLoopContent, countOf(kEndLoopContent), nullptr,        0 },
};

/* 起始关卡 */
static const char* const kEntryId = "elev_1";

// ============================================================
//  全局状态
// ============================================================

struct State {
    bool initialized = false;

    std::string savePath = "data/save.sav";
    std::string lastError;

    std::unordered_map<std::string, const Scene*> index;
    const Scene* current = nullptr;

    // 上次自动备份的时间点（time_t）。用于按间隔节流。
    std::time_t lastBackup = 0;
    // 自动备份间隔（秒），0 = 关闭。默认 10 分钟，宿主可用
    // aorb_backup_set_interval() 改。
    int backupInterval = 600;

    // 返回给外部的字符串缓存（每个 getter 一个，互不干扰）
    std::string bufId;
    std::string bufLabel;
    std::string bufTitle;
    std::string bufContent;
    std::string bufKey;
    std::string bufText;
};

State g;

const Scene* findScene(const std::string& id) {
    auto it = g.index.find(id);
    return it == g.index.end() ? nullptr : it->second;
}

std::string nowString() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
    localtime_s(&tm, &t);
    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
    return oss.str();
}

void setError(const std::string& msg) { g.lastError = msg; }
void clearError() { g.lastError.clear(); }

// 回传给宿主的日志。宿主没注册 sink 时 aorb_log_emit 是空操作。
void logAt(int level, const char* tag, const std::string& msg) {
    aorb_log_emit(level, tag, msg.c_str());
}

// 出错时统一"记错误 + 写日志"
void failAt(int level, const char* tag, const std::string& msg) {
    setError(msg);
    logAt(level, tag, msg);
}

void copyTo(char* dst, size_t cap, const std::string& src) {
    if (cap == 0) return;
    std::snprintf(dst, cap, "%s", src.c_str());
}

// ---------- 存档路径 ----------
//   data/save.sav      主存档
//   data/save.bak      上一份存档（每次写入前自动备份）
//   data/save.json     旧格式，仅用于首次迁移

std::string backupPathOf(const std::string& p) {
    std::filesystem::path fs(p);
    fs.replace_extension(".bak");
    return fs.string();
}

std::string legacyPathOf(const std::string& p) {
    std::filesystem::path fs(p);
    fs.replace_extension(".json");
    return fs.string();
}

void resetSaveData(AorbSaveData* out) {
    std::memset(out, 0, sizeof(*out));
    out->valid = 0;
    out->clean = 1;
}

// 读一个存档文件；读到有效内容返回 true，out 已填好。
// 文件不存在 / JSON 坏了 / 没有 level 字段，都返回 false（不算错误）。
bool readSaveFile(const std::string& path, AorbSaveData* out) {
    std::ifstream in(path);
    if (!in) return false;

    try {
        json j;
        in >> j;
        if (j.contains("level") && j.at("level").is_string())
            copyTo(out->level, sizeof(out->level), j.at("level").get<std::string>());
        if (j.contains("title") && j.at("title").is_string())
            copyTo(out->title, sizeof(out->title), j.at("title").get<std::string>());
        if (j.contains("time") && j.at("time").is_string())
            copyTo(out->time, sizeof(out->time), j.at("time").get<std::string>());
        if (j.contains("clean") && j.at("clean").is_boolean())
            out->clean = j.at("clean").get<bool>() ? 1 : 0;

        out->valid = (out->level[0] != '\0') ? 1 : 0;
        return out->valid != 0;
    } catch (...) {
        return false;
    }
}

// 把一份存档数据写成文件；失败返回 false（调用方决定记什么日志）
bool writeSaveFile(const std::string& path, const AorbSaveData& d) {
    json j;
    j["level"] = d.level;
    j["title"] = d.title;
    j["time"]  = d.time;
    j["clean"] = (d.clean != 0);

    std::ofstream out(path);
    if (!out) return false;
    out << j.dump(2) << "\n";
    return static_cast<bool>(out);
}

// 文件最后写入时间；文件不存在返回 time_point::min()
std::filesystem::file_time_type fileTime(const std::string& path) {
    std::error_code ec;
    auto t = std::filesystem::last_write_time(path, ec);
    return ec ? std::filesystem::file_time_type::min() : t;
}

}  // namespace

// ============================================================
//  生命周期
// ============================================================

extern "C" AORB_API int AORB_CALL aorb_init(const char* savePath) {
    clearError();
    g.index.clear();
    g.current = nullptr;

    if (savePath != nullptr && savePath[0] != '\0') g.savePath = savePath;

    for (const Scene& s : kScenes) {
        g.index.emplace(s.id, &s);
    }

    if (g.index.find(kEntryId) == g.index.end()) {
        // 只会在关卡表被改坏时发生
         failAt(AORB_LOG_ERROR, "core",
             "内置关卡表缺少入口");
        g.initialized = false;
        return AORB_ERR;
    }

    g.initialized = true;
    g.lastBackup = 0;                    //0 = 宿主下次调用自动备份时不做节流，立即落盘
    logAt(AORB_LOG_INFO, "core",
          "已加载内置关卡：" + std::to_string(g.index.size()) +
          "，入口=" + kEntryId);
    return AORB_OK;
}

extern "C" AORB_API void AORB_CALL aorb_shutdown(void) {
    logAt(AORB_LOG_INFO, "core", "核心库已关闭");
    g.index.clear();
    g.current = nullptr;
    g.initialized = false;
}

extern "C" AORB_API const char* AORB_CALL aorb_last_error(void) {
    return g.lastError.c_str();
}

extern "C" AORB_API int AORB_CALL aorb_api_version(void) {
    return AORB_API_VERSION;
}

// ============================================================
//  流程控制
// ============================================================

extern "C" AORB_API const char* AORB_CALL aorb_new_game(void) {
    clearError();
    if (!g.initialized) {
        failAt(AORB_LOG_ERROR, "core", "核心库尚未初始化");
        return nullptr;
    }

    g.current = findScene(kEntryId);
    if (g.current == nullptr) {
        failAt(AORB_LOG_ERROR, "core", "起始场景不存在");
        return nullptr;
    }

    g.bufId = g.current->id;
    logAt(AORB_LOG_INFO, "core", "新游戏开始：" + g.bufId);
    return g.bufId.c_str();
}

extern "C" AORB_API const char* AORB_CALL aorb_continue_game(void) {
    clearError();
    if (!g.initialized) {
        failAt(AORB_LOG_ERROR, "core", "核心库尚未初始化");
        return nullptr;
    }

    AorbSaveData d{};
    if (aorb_save_read(&d) != AORB_OK || !d.valid) {
        logAt(AORB_LOG_DEBUG, "core", "没有可用存档，取消继续游戏");
        return nullptr;
    }

    const Scene* s = findScene(d.level);
    if (s == nullptr) {
        // 存档保留，由调用方决定退回新游戏
        failAt(AORB_LOG_WARN, "core",
               "存档中的场景已不存在，保留存档：" + std::string(d.level));
        return nullptr;
    }
    g.current = s;
    g.bufId = g.current->id;
    logAt(AORB_LOG_INFO, "core", "从存档继续：" + g.bufId);
    return g.bufId.c_str();
}

extern "C" AORB_API const char* AORB_CALL aorb_current_scene(void) {
    if (g.current == nullptr) return "";
    g.bufId = g.current->id;
    return g.bufId.c_str();
}

extern "C" AORB_API int AORB_CALL aorb_is_ending(void) {
    if (g.current == nullptr) return 0;
    return g.current->choiceCount == 0 ? 1 : 0;
}

// ============================================================
//  展示信息
// ============================================================

extern "C" AORB_API const char* AORB_CALL aorb_scene_label(void) {
    if (g.current == nullptr) return "";
    const Scene& s = *g.current;

    // 结局关（type 4）不显示关号
    if (s.type == 4) {
        g.bufLabel = "结局";
        return g.bufLabel.c_str();
    }

    std::ostringstream oss;

    // fakeLevel 覆盖真实关号
    const int shown = (s.fakeLevel != 0) ? s.fakeLevel : s.level;
    if (shown > 0) oss << "第" << shown << "关";

    // fakeLevel2 追加后缀
    if (s.fakeLevel2 != nullptr) oss << s.fakeLevel2;

    g.bufLabel = oss.str();
    return g.bufLabel.c_str();
}

extern "C" AORB_API const char* AORB_CALL aorb_scene_title(void) {
    if (g.current == nullptr) return "";
    g.bufTitle = g.current->title;
    return g.bufTitle.c_str();
}

extern "C" AORB_API const char* AORB_CALL aorb_scene_content(void) {
    if (g.current == nullptr) return "";
    const Scene& s = *g.current;

    g.bufContent.clear();
    for (int i = 0; i < s.contentCount; ++i) {
        if (i > 0) g.bufContent += '\n';
        if (s.content[i] != nullptr) g.bufContent += s.content[i];
    }
    return g.bufContent.c_str();
}

// ============================================================
//  选项
// ============================================================

extern "C" AORB_API int AORB_CALL aorb_choice_count(void) {
    return (g.current != nullptr) ? g.current->choiceCount : 0;
}

extern "C" AORB_API const char* AORB_CALL aorb_choice_key(int index) {
    if (g.current == nullptr) return nullptr;
    if (index < 0 || index >= g.current->choiceCount) return nullptr;
    g.bufKey = g.current->choices[index].key;
    return g.bufKey.c_str();
}

extern "C" AORB_API const char* AORB_CALL aorb_choice_text(int index) {
    if (g.current == nullptr) return nullptr;
    if (index < 0 || index >= g.current->choiceCount) return nullptr;
    g.bufText = g.current->choices[index].text;
    return g.bufText.c_str();
}

extern "C" AORB_API const char* AORB_CALL aorb_choose(int index) {
    clearError();
    if (g.current == nullptr) {
        failAt(AORB_LOG_ERROR, "core", "当前没有场景");
        return nullptr;
    }

    if (index < 0 || index >= g.current->choiceCount) {
        failAt(AORB_LOG_ERROR, "core",
               "选项索引超出范围：" + std::to_string(index));
        return nullptr;
    }

    const Choice& choice = g.current->choices[index];
    const Scene* next = findScene(choice.target);
    if (next == nullptr) {
        failAt(AORB_LOG_ERROR, "core",
               "目标场景不存在：" + std::string(choice.target));
        return nullptr;
    }

    const std::string from = g.current->id;
    g.current = next;
    g.bufId = g.current->id;
    logAt(AORB_LOG_INFO, "core",
          "场景跳转：" + from + " -> " + g.bufId + "（选项 " +
          std::to_string(index) + "）");
    return g.bufId.c_str();
}

// ============================================================
//  存档
//
//  两个文件，用途不同：
//    data/save.sav  正式存档。玩家主动「保存并退出」时写入，clean = 1。
//    data/save.bak  自动备份。游戏进行中按间隔（默认 10 分钟，可调）落盘，
//                   clean = 0；玩家主动保存后作废并删除。
//
//  读取时比较两个文件的修改时间，谁新用谁：崩溃前最后一次自动备份
//  可能比上次手动保存还新，此时用 .bak 恢复，而它的 clean = 0，
//  宿主据此提示「上次未正常退出」。
// ============================================================

extern "C" AORB_API int AORB_CALL aorb_save_read(AorbSaveData* out) {
    clearError();
    if (out == nullptr) {
        failAt(AORB_LOG_ERROR, "save", "存档输出参数为空");
        return AORB_ERR;
    }

    const std::string bak = backupPathOf(g.savePath);
    const std::string legacy = legacyPathOf(g.savePath);

    // 收集主存档与备份，按修改时间从新到旧
    struct Cand {
        const std::string* path;
        std::filesystem::file_time_type when;
    };
    std::vector<Cand> cands;
    const auto never = std::filesystem::file_time_type::min();

    const auto tSav = fileTime(g.savePath);
    if (tSav != never) cands.push_back({ &g.savePath, tSav });
    const auto tBak = fileTime(bak);
    if (tBak != never) cands.push_back({ &bak, tBak });

    std::sort(cands.begin(), cands.end(),
              [](const Cand& a, const Cand& b) { return a.when > b.when; });

    for (const Cand& c : cands) {
        resetSaveData(out);
        if (!readSaveFile(*c.path, out)) {
            logAt(AORB_LOG_WARN, "save", "存档文件无法读取，已跳过：" + *c.path);
            continue;
        }
        if (*c.path == bak) {
            const bool hasSav = tSav != never;
            logAt(AORB_LOG_WARN, "save",
                hasSav ? "使用比原存档较新的自动备份：" + bak
                       : "原存档缺失，从自动备份恢复：" + bak);
        } else {
            logAt(AORB_LOG_INFO, "save",
                  "已读取存档：" + std::string(out->level) +
                  (out->clean ? " (正常退出)" : " (上次未正常退出)") +
                  "");
        }
        return AORB_OK;
    }

    // 旧格式迁移：没有 .sav / .bak，但存在旧的 save.json
    resetSaveData(out);
    if (readSaveFile(legacy, out)) {
                    logAt(AORB_LOG_INFO, "save", "正在迁移旧版存档：" + legacy);
        if (!writeSaveFile(g.savePath, *out))
                        logAt(AORB_LOG_WARN, "save", "旧版存档迁移写入失败：" + g.savePath);
        return AORB_OK;
    }

    resetSaveData(out);
    logAt(AORB_LOG_DEBUG, "save", "未找到存档文件");
    return AORB_OK;
}

extern "C" AORB_API int AORB_CALL aorb_save_write(int clean) {
    clearError();
    if (g.current == nullptr) {
        failAt(AORB_LOG_ERROR, "save", "当前没有场景，无法存档");
        return AORB_ERR;
    }

    // ---- 自动备份（clean = 0）：按间隔节流，不碰正式存档 ----
    if (clean == 0) {
        if (g.backupInterval <= 0) {
            logAt(AORB_LOG_DEBUG, "save", "自动备份已关闭");
            return AORB_OK;
        }
        const std::time_t now = std::time(nullptr);
        if (g.lastBackup != 0 && now - g.lastBackup < g.backupInterval) {
            logAt(AORB_LOG_DEBUG, "save",
                  "跳过自动备份，距上次仅 " + std::to_string(now - g.lastBackup) +
                  " 秒，小于间隔 " + std::to_string(g.backupInterval) + " 秒");
            return AORB_OK;
        }
        g.lastBackup = now;

        AorbSaveData d{};
        copyTo(d.level, sizeof(d.level), g.current->id);
        copyTo(d.title, sizeof(d.title), g.current->title);
        copyTo(d.time,  sizeof(d.time),  nowString());
        d.valid = 1;
        d.clean = 0;

        const std::string bak = backupPathOf(g.savePath);
        std::error_code ec;
        std::filesystem::create_directories(
            std::filesystem::path(bak).parent_path(), ec);

        if (!writeSaveFile(bak, d)) {
            // 备份失败不影响游戏继续
            logAt(AORB_LOG_WARN, "save", "自动备份失败：" + bak);
            return AORB_OK;
        }
          logAt(AORB_LOG_INFO, "save", "自动备份完成：" + std::string(g.current->id));
        return AORB_OK;
    }

    // ---- 正式存档（clean = 1）：写 .sav，并让自动备份作废 ----
    std::error_code ec;
    std::filesystem::create_directories(
        std::filesystem::path(g.savePath).parent_path(), ec);

    AorbSaveData d{};
    copyTo(d.level, sizeof(d.level), g.current->id);
    copyTo(d.title, sizeof(d.title), g.current->title);
    copyTo(d.time,  sizeof(d.time),  nowString());
    d.valid = 1;
    d.clean = 1;

    if (!writeSaveFile(g.savePath, d)) {
         failAt(AORB_LOG_ERROR, "save", "无法写入存档文件：" + g.savePath);
        return AORB_ERR;
    }

    const std::string bak = backupPathOf(g.savePath);
    const bool hadBackup = std::filesystem::exists(bak, ec);
    if (hadBackup) std::filesystem::remove(bak, ec);

    g.lastBackup = std::time(nullptr);   // 保存后重新计时
    logAt(AORB_LOG_INFO, "save",
          "正式存档已写入：" + std::string(g.current->id) +
          (hadBackup ? "（已删除旧备份）" : ""));
    return AORB_OK;
}

extern "C" AORB_API int AORB_CALL aorb_save_clear(void) {
    clearError();

    // 三个文件一起清：只删 .sav 会让旧的 .bak 或 save.json 在下次读取时复活
    int removed = 0;
    for (const std::string& p : { g.savePath, backupPathOf(g.savePath), legacyPathOf(g.savePath) }) {
        std::error_code ec;
        if (std::filesystem::remove(p, ec)) ++removed;
        if (ec) {
                 failAt(AORB_LOG_ERROR, "save", "无法删除文件：" + p + "，原因：" + ec.message());
            return AORB_ERR;
        }
    }
    g.lastBackup = 0;                    // 下一次进关卡重新备份
        logAt(AORB_LOG_INFO, "save", "存档已清除（删除 " + std::to_string(removed) + " 个文件）");
    return AORB_OK;
}

// ============================================================
//  自动备份间隔
// ============================================================

extern "C" AORB_API void AORB_CALL aorb_backup_set_interval(int seconds) {
    g.backupInterval = (seconds > 0) ? seconds : 0;
    logAt(AORB_LOG_INFO, "save",
          (g.backupInterval > 0)
              ? "自动备份间隔 = " + std::to_string(g.backupInterval) + " 秒"
              : "自动备份已关闭");
}

extern "C" AORB_API int AORB_CALL aorb_backup_get_interval(void) {
    return g.backupInterval;
}

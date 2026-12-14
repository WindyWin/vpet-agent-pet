# Todo: trang Tổng quan và bộ chuyển danh sách · spec

- Trạng thái: **đã làm cả ba đợt** (2026-12-14), trừ việc chỉnh ngưỡng 120 giây và 15/30 việc, chờ dùng thử. Bằng
  chứng ở ADR 0068.
- Đợt 3: dải hỏi thư mục gọn còn một dòng ("<thư mục>: chưa có danh sách" · Tạo · Gắn vào… · ⋯ · ✕).
- Thêm trong đợt 2 theo yêu cầu: bỏ tích hoặc hoàn tác một lần tích thì pet chạy hoạt ảnh thất bại (trigger
  `todo-undone`, mặc định là trạng thái `error` của pet). Trigger `todo-heavy` không mang theo mức.
- Lệch khi làm đợt 1: ô soạn có dòng đích, nút + và bộ chuyển chọn đích được làm sớm từ đợt 2, vì Tổng quan là
  trang mở đầu nên phải thêm được việc. Trang ghi chú vẫn được giữ khi mở lại trong 120 giây (để đi chụp màn hình rồi
  dán vào), khác mục "Mở panel và chip đếm".
- Nối tiếp [todo-spec.md](todo-spec.md) và [ADR 0066](../../starter/docs/adr/0066-todo-lists.md). Khi duyệt xong sẽ
  viết ADR 0068 (Proposed) bằng tiếng Anh, theo quy ước của `starter/docs/adr/`.
- Hình minh hoạ theo spec: [mockup v3](todo-dashboard-mockup-v3.png), ghi chú [mockup v3](todo-dashboard-mockup-v3.vi.md).
  Bản concept v2 trước đó (không đưa vào repo vì chứa dữ liệu thật) khác spec ở ba chỗ, ghi ở mục "Khác với
  concept v2".
- Quyết định: [ADR 0068](../../starter/docs/adr/0068-todo-overview.md) (Proposed).

## Vấn đề

1. Panel mở vào danh sách của phiên gần nhất. Muốn rà việc của các project khác phải mở menu, chọn từng danh
   sách hoặc vào "Tất cả danh sách". Chế độ này chỉ xếp chồng mọi việc, không có số liệu hay thứ tự ưu tiên,
   và không thêm được việc.
2. Menu chọn danh sách là menu hệ thống màu tối, lệch hẳn với panel tông kem. Menu chỉ có tên và số việc,
   không tìm được và không dùng phím tắt được.
3. Không có nơi nhìn một lần là biết việc nào gấp ở project nào.

Dữ liệu thực tế hiện tại: 5 việc mở ở 2 project, tất cả nằm trong `## Now`, không có hạn và không có `!`.
Thiết kế phải hữu ích nhất cho đúng trường hợp này, không chỉ khi có hạn và cờ.

## Mục tiêu và ngoài phạm vi

Mục tiêu:

- Mở panel là thấy toàn cảnh: việc gấp (nếu có), rồi mọi việc đang mở theo từng project.
- Xử lý việc ngay trên Tổng quan: tick, sửa tên, mở ghi chú, đổi hạn, bật/tắt `!`, chuyển nhóm, xoá, hoàn tác.
- Thêm việc từ Tổng quan mà không phải vào project trước.
- Bộ chuyển danh sách có tìm kiếm và dùng được hoàn toàn bằng bàn phím.
- Project của phiên gần nhất luôn cách một lần bấm.

Ngoài phạm vi:

- Tuổi của việc, ngày tạo, lịch sử sửa. File không lưu những thứ này và spec không thêm.
- Tìm kiếm nội dung việc. Ô tìm chỉ tìm danh sách. Tìm việc thuộc "Later" của todo-spec.
- Kéo thả trên Tổng quan, việc lặp lại, gửi việc cho một phiên agent.

## Quy tắc giữ nguyên

- File Markdown vẫn là nơi lưu duy nhất. Không thêm cơ sở dữ liệu, không thêm thư viện.
- Mỗi thao tác đọc lại file, sửa đúng dòng của việc, lưu nguyên tử và ghi vào Undo, như hiện tại.
- Nội dung việc không rời máy và không đi vào hook, sự kiện, log hay recap.
- Màu: đỏ chỉ dùng cho nhãn quá hạn và badge phiên, cam cho `!`, nền kem và chữ nâu.
- Chuỗi hiển thị bọc `tr()` và có bản tiếng Việt trong `agent-pet_vi.ts`.

## Cấu trúc panel

Panel có ba trang chính. Các trang phụ hiện có (hỏi thư mục mới, thư mục liên kết, đặt tên, ghi chú) giữ nguyên
và quay về trang đã mở chúng.

| Trang | Vào bằng | Thay cho |
| --- | --- | --- |
| **Tổng quan** | Mở panel, chọn "Tổng quan" trong bộ chuyển, `Alt+←` hoặc nút ← từ trang danh sách | Chế độ "Tất cả danh sách" (bỏ hẳn) |
| **Danh sách** (Checklist / Markdown) | Bấm tên project, nút ›, phiên gần nhất, bộ chuyển | Giữ như hiện tại, thêm nút ← Tổng quan |
| **Bộ chuyển** (lớp nổi) | Bấm tiêu đề, `Ctrl+K` | Menu tối hiện tại |

### Kích thước

- Tổng quan và trang danh sách dùng chung khung **380 × 520** (đơn vị logic; hiện tại 340 × 420), để chuyển trang
  không làm panel đổi cỡ và nhảy chỗ.
- Chiều cao bị giới hạn bởi `availableGeometry()` của màn hình chứa pet, trừ 24 px lề. Trên 1366 × 768 có thanh
  tác vụ 40 px thì vẫn đủ 520. Thấp hơn thì panel thấp theo và nội dung cuộn.
- Trang ghi chú có ảnh vẫn mở rộng lên 520 × 640 như hiện tại.
- Vị trí đặt giữ như `TodoPanel::place`: cạnh pet, ngang chân, ưu tiên bên trái.

## Trang Tổng quan

```text
┌ Tổng quan ▾                      📌 ┐
│ ▸ Phiên gần nhất: web-shop        ›│  dải phiên
│ [Tất cả 5]  [Cần chú ý 2]           │  bộ lọc, chỉ khi có việc gấp
│ (15 việc đang mở. Làm hết thật à? ✕)│  lời nhắc tải, chỉ khi ≥ 15 việc
│ ─────────────────────────────────── │
│ ⌄ web-shop             3   +   ›   │  tiêu đề project
│   Now                               │  tên nhóm (chữ nhỏ, chỉ khi file có >1 nhóm mở)
│   ☐ Sửa lỗi giỏ hàng trống          │
│   ☐ Thêm trang đổi mật khẩu     🖼  │
│   ☐ …                               │
│ ⌄ api-gateway          2   +   ›   │
│   ☐ Cập nhật chứng chỉ staging      │
│   ☐ Gộp nhánh refactor-auth         │
│ › Danh sách trống (2)               │  thu gọn
│ ─────────────────────────────────── │
│ Vào: web-shop ▾                     │  ô thêm việc
│ [ Thêm việc… (@2d, !)          ] [+]│
└ Đã thêm vào api-gateway · Hoàn tác  ┘  chân trang
```

### Dải phiên gần nhất

- Một dòng dưới tiêu đề: "Phiên gần nhất: <tên danh sách> ›". Bấm vào thì mở trang danh sách đó.
- Thư mục phiên chưa có danh sách thì dải đổi thành **"Phiên ở ~/work/api chưa có danh sách"**, kèm **Tạo "api"**,
  **Gắn vào…** và nút ✕ (tương đương "Không phải bây giờ"). Mục "Không hỏi thư mục này nữa" nằm trong menu ⋯
  của dải. Như vậy câu hỏi không chiếm cả panel như trang Prompt hiện nay, và Tổng quan vẫn dùng được. Trang
  Prompt cũ bị bỏ hẳn, mọi cách mở panel đều dùng dải này.
- Chưa có phiên nào trong lần chạy này, hoặc thư mục bị bỏ qua: ẩn dải.

### Bộ lọc việc gấp

- "Gấp" là việc chưa xong và **quá hạn**, **đến hạn hôm nay**, hoặc **có `!`**. Định nghĩa này đã có trong
  `rebuild()` để xếp hạng.
- Chỉ khi có ít nhất một việc gấp mới hiện hai nút **Tất cả N** và **Cần chú ý M**. Nút Cần chú ý có màu hổ phách
  nếu trong đó có việc quá hạn.
- Chọn "Cần chú ý" thì chỉ còn việc gấp, vẫn gom theo project. Project không còn việc nào thì ẩn. Lựa chọn lọc
  được nhớ trong lần chạy, nhưng tự quay về "Tất cả" khi không còn việc gấp.
- Hai nút nằm ở đầu trang, ngay dưới dải phiên. Không có mục "Cần chú ý" riêng như concept v2, để không việc nào
  hiện hai lần. Lý do ở mục "Khác với concept v2". (Đã chốt.)

### Nhóm theo project

- Thứ tự project: project của phiên gần nhất, rồi các project khác theo tên (không phân biệt hoa thường, theo
  `QCollator` của ngôn ngữ giao diện), cuối cùng là **Hộp chung**. Thứ tự này cố định, không nhảy theo mức gấp.
- Tiêu đề project cao 40 px và có ba vùng bấm:
  - Mũi tên và tên: mở hoặc thu nhóm.
  - **+**: chuyển ô thêm việc sang project này và đặt con trỏ vào ô đó.
  - **›**: mở trang danh sách của project.
  Số việc mở nằm cạnh tên, màu hổ phách nếu project có việc quá hạn.
- Trong một project, việc giữ thứ tự hiện có: quá hạn, hôm nay, `!`, rồi theo thứ tự trong file. Tên nhóm
  (`Now`, `Next`, nhóm tự đặt) chỉ hiện dạng chữ nhỏ khi file có từ hai nhóm mở trở lên. `Done` không hiện trên
  Tổng quan.
- **Không giới hạn số việc** mỗi project: Tổng quan hiện mọi việc mở. Người dùng tự quản lý tải của mình, panel
  không giấu việc đi. Muốn gọn thì thu từng project lại. Khi tải quá nhiều thì có lời nhắc vui (mục "Lời nhắc tải").
- Danh sách không còn việc mở được gom vào mục thu gọn **"Danh sách trống (N)"** ở cuối. Riêng project của phiên
  gần nhất thì vẫn ở đầu dù trống, kèm dòng "Chưa có việc".
- Trạng thái mở hoặc thu của từng project được nhớ trong lần chạy (dùng `collapsed_` như hiện tại).

### Lời nhắc tải

Thay cho việc cắt bớt danh sách, panel nói đùa một câu khi tổng số việc mở (mọi danh sách, kể cả Hộp chung)
vượt ngưỡng. Mục đích là để người dùng tự nhìn lại, không phải để cấm hay doạ.

- Hai mức, đếm việc mở trên mọi danh sách:
  - **Từ 15 việc:** mức nhẹ. Ví dụ: "15 việc đang mở. Bạn định làm hết thật à?", "Danh sách này dài hơn cái đuôi
    của mình rồi đó."
  - **Từ 30 việc:** mức đậm hơn. Ví dụ: "30 việc! Mình đi pha cà phê cho bạn nhé?", "Làm hết chỗ này chắc phải
    sang năm. Chọn ba việc cho hôm nay thôi?"
- Là giọng của pet: chuỗi trong ngữ cảnh `Pet`, mỗi mức có 4–5 câu, `%1` là số việc. Câu được chọn theo ngày
  (băm ngày và mức), nên trong một ngày không đổi mỗi lần mở panel.
- Hiện thành một dòng chữ nghiêng màu nâu nhạt ngay dưới bộ lọc, kèm ✕. Không dùng đỏ hay hổ phách, vì đây không
  phải cảnh báo lỗi. Bấm ✕ thì ẩn đến hết ngày, trừ khi số việc lên tới mức kế tiếp.
- Bộ lọc "Cần chú ý" đang bật thì không hiện, vì lúc đó người dùng đã đang tự lọc.
- Ngưỡng là hằng số trong code, chưa đưa vào Cài đặt. Triển khai với 15 và 30 trước, dùng thử rồi chỉnh.

#### Pet phản ứng khi tải vượt ngưỡng

Dòng chữ chỉ thấy được khi panel mở. Ngoài nó, pet cũng phản ứng bằng hoạt ảnh, đi qua hệ trigger sẵn có
(`src/animation/triggers.json`, ADR 0035), giống `todo-done` và `todo-due`:

- Thêm cue `todo-heavy` (loại `reaction`) vào `cues.json` và trigger `todo-heavy` lớp **surprise**, cues
  `["todo-heavy"]`. Lớp surprise phát ngay hoặc bỏ qua, và nhường cho phiên đang cần người dùng, nên không chen
  vào lúc agent hỏi quyền.
- Chỉ bắn khi **người dùng thêm việc** làm tổng số vượt ngưỡng **theo chiều tăng** (14 → 15, 29 → 30), từ panel
  hay từ ô soạn. Không bắn khi khởi động, khi đọc lại file sửa từ ngoài, hay khi hoàn tác một lần tick.
- Mỗi mức bắn tối đa một lần mỗi ngày. Ngày và mức đã bắn lưu trong `todo/state.json`, nên khởi động lại không
  bắn lại.
- Code chỉ bắn trigger kèm mức (1 hoặc 2), không gửi tên hay nội dung việc. Catalog của pet quyết định phát gì.
  VPet được gán một pool phản ứng có sẵn trông "choáng" hoặc "toát mồ hôi" (chọn khi làm, xem trước bằng
  `--preview`). Mức 2 có thể dùng biến thể mạnh hơn nếu catalog có. Pet không gán cue này thì không phát gì, chỉ
  còn dòng chữ trong panel.
- Plugin pack ghi đè được qua `events.json` như mọi trigger khác. Thêm mục này vào `docs/plugins.md`.
- Bong bóng thoại: không có. Câu đùa chỉ nằm trong panel, để pet không nói chen khi bạn đang làm việc khác.

Có thể làm thêm (đợt 3, chờ dùng thử): trigger `todo-clear` khi tick việc cuối cùng của mọi danh sách, cues
`["todo-clear", "milestone", "celebrate"]`.

### Dòng việc

Dùng chung delegate với trang danh sách, nên hai trang có cùng hình thức và cùng thao tác:

| Thao tác | Kết quả |
| --- | --- |
| Bấm ô tích, `Space` | Chuyển việc sang `Done` của file đó, chạy hiệu ứng ăn mừng, hiện "Đã chuyển vào Done · Hoàn tác" |
| Bấm vào chữ, `F2` | Sửa tên tại chỗ |
| Bấm phần còn lại của dòng, `→` | Mở ghi chú. Nút quay lại đưa về Tổng quan, đúng vị trí cuộn |
| Chuột phải, `Shift+F10`, nút ⋯ khi rê chuột | Menu dòng, xem bên dưới |
| `Delete` | Xoá việc, có hoàn tác |
| Dán hoặc kéo ảnh vào dòng | Gắn ảnh vào ghi chú, như hiện tại |

Menu dòng (dùng cho **cả hai trang**, hiện tại chưa có):

- **Hạn**: Hôm nay · Ngày mai · Tuần sau · Chọn ngày… · Bỏ hạn. Đổi token `@` trên dòng của việc.
- **Quan trọng**: bật hoặc tắt `!`.
- **Chuyển vào nhóm**: liệt kê các nhóm mở của file đó (không cố định là Now và Next), dùng `Document::move`.
- **Mở danh sách**: chỉ có trên Tổng quan. Mở project và chọn sẵn việc này.
- **Xoá**.

Kéo thả để sắp xếp chỉ có ở trang danh sách, vì thứ tự trên Tổng quan không phải thứ tự trong file.

### Thêm việc từ Tổng quan

- Ô soạn ở chân trang chính là `TodoComposer` (dòng đầu là tên, các dòng sau là ghi chú, dán ảnh, ngày, giờ,
  `Ctrl+Enter`). Phía trên ô soạn có thêm một dòng đích: **"Vào: <tên> ▾"**.
- Đích mặc định: project của phiên gần nhất nếu đã khớp một danh sách, nếu không thì **Hộp chung**.
- Đổi đích bằng nút **+** trên tiêu đề project, hoặc bấm "Vào: … ▾" để mở bộ chuyển ở chế độ chọn đích (không
  có mục Tổng quan và Danh sách mới).
- Đã gõ dở thì đích không tự đổi khi có phiên mới. Khi ô soạn trống và có phiên mới thì đích theo phiên đó.
- Việc được thêm vào nhóm mở đầu tiên của file, như `Document::add` đang làm. Sau khi thêm, project đích được mở
  ra, việc mới được chọn và cuộn tới, chân trang hiện **"Đã thêm vào <tên> · Hoàn tác"**.
- Gõ phím khi đang chọn một dòng thì chữ đi vào ô soạn, như `TodoTree::typed` hiện nay. Đích vẫn không đổi theo
  dòng đang chọn, để việc không rơi vào project ngoài ý muốn.
- Trang danh sách vẫn dùng ô soạn như cũ và không có dòng đích, vì đích chính là danh sách đang mở.
- Không dùng cú pháp `#project` trong ô gõ, vì dễ lẫn với nội dung như "fix issue #62".

### Trạng thái đặc biệt

| Trường hợp | Hiển thị |
| --- | --- |
| Có việc mở, không có việc gấp | Không có bộ lọc. Dải phiên rồi đến các project ngay (trường hợp của dữ liệu hiện tại) |
| Có danh sách nhưng không còn việc mở | Dấu tích lớn và "Đã xong mọi việc", dưới là các danh sách với nút ›, ô thêm việc vẫn ở đó |
| Chưa có danh sách nào | "Chưa có việc nào. Gõ việc đầu tiên bên dưới." Đích là Hộp chung |
| Từ 15 danh sách trở lên | Không đổi cách hiển thị. Danh sách trống đã được gom, phần còn lại cuộn, project thu được |
| Từ 15 việc mở trở lên | Lời nhắc tải dưới bộ lọc (mục "Lời nhắc tải") |
| Tên dài | Tên việc xuống dòng như hiện tại. Tên project một dòng, cắt bằng `…`, đầy đủ ở tooltip và tên truy cập |
| File bị sửa từ ngoài | Đọc lại như hiện tại. Nếu dòng đang sửa không còn, đóng ô sửa và báo "Danh sách vừa đổi" |
| Danh sách bị xoá hoặc gộp khi đang mở | Về Tổng quan (hiện tại về Hộp chung) |

## Bộ chuyển danh sách

Một lớp nổi (`QFrame` với `Qt::Popup`) cùng tông với panel, rộng bằng panel trừ lề, cao tối đa 360.

```text
┌──────────────────────────────────┐
│ 🔍 Tìm danh sách hoặc thư mục…   │
│ ▦ Tổng quan                   ✓  │
│ PHIÊN GẦN NHẤT                    │
│ WS web-shop                    3  │
│    ~/code/web-shop                │
│ VỪA MỞ                            │
│ AG api-gateway                 2  │
│ TẤT CẢ                            │
│ BL blog                        0  │
│ HC Hộp chung                   0  │
│ + Danh sách mới…                  │
│ ↑↓ chọn · Enter mở · Esc đóng     │
└──────────────────────────────────┘
```

- Mỗi dòng gồm: ô hai chữ cái đầu (màu nền lấy từ băm slug, trong một bảng 6 màu ấm), tên, dòng phụ là thư mục
  liên kết đầu tiên (rút `~`) hoặc remote, nếu không có thì là slug, và số việc mở (hổ phách nếu có việc quá hạn).
  Có dấu ✓ ở trang đang xem.
- Các mục: **Tổng quan** luôn ở đầu, **Phiên gần nhất** (nếu có và khác trang đang xem), **Vừa mở** (tối đa 3,
  không lặp các mục trên), **Tất cả** (theo tên, Hộp chung cuối), rồi **+ Danh sách mới…**. Mỗi danh sách chỉ
  xuất hiện một lần.
- Khi gõ tìm: bỏ các tiêu đề nhóm, chỉ còn kết quả xếp theo độ khớp (khớp đầu tên, rồi khớp đầu từ, rồi chứa).
  Tìm theo tên, slug và thư mục liên kết. Không phân biệt hoa thường và dấu: tách dấu bằng
  `QString::normalized(NFD)` rồi bỏ dấu, `đ`/`Đ` xử lý riêng thành `d`. Ví dụ "so bep" khớp "Sổ Bếp".
  Không có kết quả thì hiện "Không tìm thấy" cùng **+ Tạo danh sách "<chữ đã gõ>"**.
- Phím: gõ là tìm, `↑/↓` chọn, `Enter` mở, `Esc` chỉ đóng lớp nổi chứ không đóng panel. Lớp nổi đang mở thì bấm
  ra ngoài không đóng panel (cùng cơ chế `activePopupWidget()` đã có).
- Chế độ chọn đích (từ "Vào: … ▾"): không có Tổng quan và Danh sách mới, `Enter` chỉ đổi đích.

### "Vừa mở"

- Là lối tắt tới các danh sách bạn vừa xem, giống mục "Gần đây" trong hình tham khảo. Ví dụ bạn vừa mở
  api-gateway rồi quay về Tổng quan, thì lần sau mở bộ chuyển, api-gateway nằm ngay dưới Phiên gần nhất,
  khỏi phải tìm trong mục Tất cả.
- Ghi lại mỗi khi trang danh sách được mở, tối đa 3 slug, mới nhất trước.
- **Nhớ qua lần khởi động** (đã chốt): lưu khoá `recent_lists` (mảng slug) trong `todo/state.json`, file trạng
  thái riêng của todo, ghi nguyên tử như hiện tại, không đụng `preferences.json`.
- Khi đọc: bỏ slug không còn danh sách. Khi danh sách bị đổi slug hoặc gộp: cập nhật hoặc bỏ slug cũ trong
  `recent_lists`. Chỉ lưu slug, không lưu tên hay nội dung việc.
- Chưa có lịch sử (lần chạy đầu) thì mục này ẩn.

## Điều hướng và bàn phím

| Phím | Ở đâu | Tác dụng |
| --- | --- | --- |
| `Ctrl+K` | Mọi trang chính | Mở bộ chuyển, con trỏ ở ô tìm |
| `Alt+←`, `Backspace` khi không ở ô nhập | Trang danh sách | Về Tổng quan, giữ vị trí cuộn và dòng đang chọn |
| `Ctrl+N` | Mọi trang chính | Con trỏ vào ô soạn |
| `Ctrl+Tab` | Trang danh sách | Đổi Checklist và Markdown |
| `↑/↓`, `Space`, `F2`, `Delete`, `→` | Danh sách việc | Như bảng "Dòng việc" |
| `Enter` trên tiêu đề project | Tổng quan | Mở hoặc thu nhóm |
| `Ctrl+Enter` trên tiêu đề project | Tổng quan | Mở trang danh sách |
| `Esc` | Ghi chú → danh sách hoặc Tổng quan → đóng panel | Lùi từng bước. Ở Tổng quan thì đóng panel |
| `Ctrl+Z` | Ngoài ô nhập | Hoàn tác thao tác gần nhất của panel, kể cả sau khi đổi trang |

Nút ← trên tiêu đề trang danh sách: **"← Tổng quan"**, cạnh tên danh sách và ▾ mở bộ chuyển.

Undo: bỏ quy tắc hiện tại là xoá ngăn hoàn tác khi đổi danh sách (`showList` gọi `undos_.clear()`). Mỗi bản ghi
Undo đã mang đường dẫn file và nội dung trước/sau, nên vẫn an toàn khi đổi trang.

## Mở panel và chip đếm

Trang mở đầu theo quy tắc **"quay lại nếu vừa đóng"**:

- Khi panel đóng, ghi lại trang đang xem (Tổng quan hoặc danh sách nào, chế độ Checklist hay Markdown), vị trí
  cuộn, dòng đang chọn và thời điểm đóng.
- Mở lại **trong vòng 120 giây**: về đúng trang đó, đúng vị trí cuộn và dòng đang chọn. Trường hợp này là đóng
  panel để xem code hay terminal một chút rồi quay lại làm tiếp.
- Mở lại **sau 120 giây**: vào **Tổng quan**, cuộn lên đầu. Đã lâu thì nên nhìn lại toàn cảnh.
- Ngưỡng 120 giây là hằng số trong code, chưa đưa vào Cài đặt.
- Trang phụ (ghi chú, đặt tên, thư mục liên kết) không được nhớ: vừa đóng thì về trang chính đã mở trang phụ đó.
  Ô soạn đang gõ dở thì luôn được giữ, dù sau bao lâu, như hiện tại.
- Danh sách đã nhớ bị xoá hoặc gộp trong lúc panel đóng: vào Tổng quan.
- Ngoại lệ, không xét thời gian:
  - Panel đang ghim thì không đóng, nên không có gì để nhớ.
  - Mở từ lời nhắc hạn ("Mở"): vào Tổng quan, mở project của việc đó, chọn và cuộn tới việc.
  - Chạy `agent-pet todo open --list X` (đợt 3): vào đúng danh sách được chỉ.
- Mọi cách mở còn lại (bấm chip, menu chuột phải, khay, `agent-pet todo open`) dùng quy tắc trên.

Chip đếm:

- Chip ở chân pet **đếm tổng việc mở của mọi danh sách**, kể cả Hộp chung. Con số không phụ thuộc phiên nào gần
  nhất hay panel đang hiện trang nào, nên không nhảy khi mở panel hay khi chuyển phiên.
- Màu hổ phách khi có việc quá hạn ở bất kỳ danh sách nào.
- Bỏ quy tắc hiện tại "khi panel mở thì chip đếm thứ panel đang hiện" và "đếm theo danh sách của phiên".
- Tooltip của chip nói rõ: "7 việc đang mở ở 3 danh sách", thêm "2 quá hạn" nếu có.
- Tuỳ chọn CLI (đợt 3): `agent-pet todo open --list X` mở thẳng một danh sách, để gán phím tắt.

## Khác với concept v2

| Concept v2 | Spec | Lý do |
| --- | --- | --- |
| Mục "Cần chú ý" riêng ở đầu, việc gấp hiện cả ở đó và trong project | Nút lọc "Cần chú ý", mỗi việc chỉ hiện một lần | Hiện hai lần làm số đếm và dòng đang chọn khó hiểu, Undo hoặc tick ở một chỗ lại làm dòng kia biến mất. Việc gấp vốn đã nổi lên đầu mỗi project |
| "+ Thêm việc" mở một biểu mẫu riêng với ô chọn Dự án | Ô soạn luôn ở chân trang, có dòng "Vào: … ▾" | Bớt một bước. Đích mặc định đúng trong đa số trường hợp |
| Bấm tên việc ở Tổng quan để mở ghi chú | Bấm chữ để sửa, bấm phần còn lại để mở ghi chú, giống trang danh sách | Một thao tác chỉ có một nghĩa trên cả hai trang |

Cũng trong spec, chưa có trong mockup: dải hỏi thư mục mới thay cho trang Prompt, lời nhắc tải, mục "Danh sách
trống".

## Kiến trúc

Không có target mới. Mọi thay đổi nằm trong `pet_ui` (`src/desktop/`) và một hàm nhỏ trong `pet_todo`.

| Phần | Thay đổi |
| --- | --- |
| `todo/document` | `setDue(line, Due)` và `setImportant(line, bool)`, sửa token đúng chỗ như `rename`. Có test round trip |
| `todo/projects` hoặc tiện ích mới | `foldForSearch(QString)` để bỏ dấu, có test riêng cho `đ` |
| `desktop/todo_panel` | Trang `Overview` thay cho `allLists`. `rebuild()` tách thành hai hàm dựng cây: overview (project → nhóm → việc, lọc gấp, lời nhắc tải) và list (như hiện tại). Thêm dải phiên, nút ←, dòng đích, menu dòng, chuyển các thao tác dòng sang dùng slug của từng item (phần lớn đã làm vậy) |
| `desktop/todo_switcher.*` (mới) | Lớp nổi: ô tìm, `QListView` với model và delegate riêng, chế độ "mở" và "chọn đích" |
| `desktop/todo_composer` | Thêm dòng đích (ẩn được), tín hiệu đổi đích |
| `desktop/todos` (`TodoHub`) | `open()` vào Tổng quan. Đưa phiên gần nhất và thư mục chưa liên kết cho panel dưới dạng dữ liệu cho dải phiên, thay vì gọi `askAbout`. Nhớ trang, cuộn, dòng chọn và thời điểm đóng cho quy tắc 120 giây (đồng hồ tiêm được để test). Chip đếm tổng. `showTask` chọn việc trên Tổng quan |
| `animation/cues.json`, `triggers.json`, `assets/vpet/animations.json` | Cue và trigger `todo-heavy` (surprise), pool của VPet. Không thêm khung hình mới |
| `todo/state.json` | Khoá `recent_lists` và ngày/mức `todo-heavy` đã bắn |
| `i18n` | Chuỗi mới trong ngữ cảnh `TodoPanel` và `Todo`, bản tiếng Việt |

Hiệu năng: Tổng quan đọc mọi file mỗi lần dựng, như "Tất cả danh sách" hiện tại. Test 5.000 việc của ADR 0066
đã đo việc đọc. Thêm một test đo thời gian dựng Tổng quan với 30 danh sách × 100 việc, mục tiêu dưới 50 ms.

## Kế hoạch triển khai

Một nhánh, một PR mỗi đợt. Đợt nào cũng có test, bản dịch, cập nhật tài liệu và chạy đủ `ctest`.

### Đợt 0: chốt thiết kế (không code)

1. Bạn trả lời các câu hỏi bên dưới. Mình sửa spec theo.
2. Nhờ Codex vẽ lại mockup v3 theo spec: lọc thay cho mục riêng, ô soạn có dòng đích, dải hỏi thư mục, lời nhắc
   tải, bộ chuyển ở chế độ tìm. Bạn duyệt hình.
3. Viết ADR 0068 (Proposed) và thêm một dòng vào `adr/README.md`. Commit spec, mockup và ADR thành một PR tài liệu.

### Đợt 1: Tổng quan và bộ chuyển

- Trang Tổng quan (dải phiên, nhóm theo project, mọi việc mở, danh sách trống, trạng thái rỗng, lời nhắc tải), bỏ
  chế độ `allLists`. Quy tắc mở "quay lại nếu vừa đóng" (120 giây), nút ← và `Alt+←`.
- Bộ chuyển với tìm kiếm không dấu, các mục Tổng quan, Phiên gần nhất, Vừa mở (lưu `recent_lists`), Tất cả,
  Danh sách mới.
- Dải hỏi thư mục mới thay cho trang Prompt.
- Khung 380 × 520 bị giới hạn theo màn hình. Chip đếm theo quy tắc mới. Undo giữ khi đổi trang.
- Test (`todo-ui`):
  - Tổng quan với 3 + 2 việc `Now` không hạn hiện đủ 5 việc.
  - Tick, sửa tên, xoá và hoàn tác từ Tổng quan ghi đúng file.
  - Project 40 việc hiện đủ 40. Lời nhắc tải hiện ở 15 và 30 việc, không hiện ở 14, câu không đổi trong ngày,
    ✕ ẩn đến hết ngày nhưng hiện lại khi lên mức 30.
  - Mở lại sau 119 giây về đúng danh sách và dòng đang chọn, sau 121 giây về Tổng quan (đồng hồ giả). Danh sách
    đã nhớ bị xoá thì về Tổng quan.
  - Thứ tự project, Hộp chung ở cuối, mục "Danh sách trống".
  - Bộ chuyển: "so bep" khớp "Sổ Bếp", "dang" khớp "Đặng", phím mũi tên và Enter, `Esc` không đóng panel,
    bấm ra ngoài khi lớp nổi đang mở không đóng panel.
  - Dải phiên: tạo danh sách, gắn vào danh sách có sẵn, ✕.
  - "Vừa mở" còn sau khi dựng lại hub từ cùng thư mục dữ liệu, bỏ slug đã xoá, theo slug mới khi đổi tên.
  - Panel nằm gọn trong 1366 × 768.
  - Chip đếm tổng mọi danh sách, không đổi số khi mở panel hay khi có phiên mới.
- Tài liệu: phần Todo trong `starter/README.md`, đánh dấu chỗ thay đổi trong `todo-spec.md`, bằng chứng trong ADR 0068.

### Đợt 2: thao tác tại chỗ và thêm việc có đích

- `Document::setDue` và `setImportant`, menu dòng (Hạn, Quan trọng, Chuyển vào nhóm, Mở danh sách, Xoá) trên cả
  hai trang.
- Bộ lọc "Tất cả / Cần chú ý".
- Ô soạn trên Tổng quan có dòng đích, nút + trên tiêu đề project, bộ chuyển ở chế độ chọn đích, "Đã thêm vào … ·
  Hoàn tác".
- Test: round trip của `setDue` và `setImportant` (dòng có ghi chú, token ở giữa dòng, CRLF). Đích mặc định theo
  phiên, chuyển sang Hộp chung khi phiên chưa có danh sách. Đích không đổi khi đang gõ dở mà có phiên mới. Bộ lọc
  tự tắt khi hết việc gấp. Chuyển nhóm qua menu.
- Trigger `todo-heavy`: cue và trigger mới, gán pool cho VPet, `docs/plugins.md`. Test: thêm việc thứ 15 bắn mức 1
  đúng một lần, việc thứ 30 bắn mức 2, không bắn khi khởi động hay đọc lại file, không bắn lại trong ngày kể cả
  sau khi dựng lại hub. `verify_assets.py` và test catalog vẫn qua.

### Đợt 3: tuỳ chọn, làm sau khi đã dùng thử

- Chỉnh ngưỡng 120 giây và 15/30 việc theo trải nghiệm thực tế.
- Trigger `todo-clear` khi hết sạch việc.
- `agent-pet todo open --list X`.
- Chuyển việc sang danh sách khác (một thao tác Store sửa hai file, Undo ghi cả hai).

## Đã chốt (2026-12-14)

1. **Việc gấp:** nút lọc "Tất cả / Cần chú ý" ở đầu trang, không có mục riêng.
2. **Trang mở đầu:** mở lại trong vòng 120 giây thì về trang lúc đóng, sau đó thì về Tổng quan.
3. **"Vừa mở":** nhớ qua lần khởi động, lưu trong `todo/state.json`.
4. **Chip:** đếm tổng việc mở của mọi danh sách, hổ phách khi có quá hạn ở bất kỳ đâu.
5. **Số việc trên Tổng quan:** không giới hạn. Thay bằng lời nhắc tải vui ở mức 15 và 30 việc, kèm trigger
   hoạt ảnh `todo-heavy`.
6. **Ngưỡng:** triển khai với 120 giây và 15/30 việc, chỉnh sau khi dùng thử.

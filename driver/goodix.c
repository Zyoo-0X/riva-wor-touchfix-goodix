/* Experimental GT917D touch driver for Redmi 5A (riva): polled QUP v2 I2C + Virtual HID. */
#include <ntddk.h>
#include <wdf.h>
#include <vhf.h>
#include <ntstrsafe.h>

#define ADDR 0x5D
#define MAXP 5
#define R(o) READ_REGISTER_ULONG((PULONG)(c->Regs + (o)))
#define W(o, v) WRITE_REGISTER_ULONG((PULONG)(c->Regs + (o)), (v))

typedef struct { PUCHAR Regs; SIZE_T Len; VHFHANDLE Vhf; WDFTIMER Timer; UCHAR Down; USHORT X[16], Y[16]; ULONG Errors; volatile LONG Stop; } CTX;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(CTX, Ctx)

#pragma pack(push, 1)
typedef struct { UCHAR Tip, Id; USHORT X, Y; } FINGER;
typedef struct { UCHAR ReportId; FINGER F[MAXP]; UCHAR Count; } REPORT;
#pragma pack(pop)

#define FNG 0x09,0x22,0xA1,0x02, 0x09,0x42,0x15,0x00,0x25,0x01,0x75,0x01,0x95,0x01,0x81,0x02, \
  0x95,0x07,0x81,0x03, 0x75,0x08,0x95,0x01,0x25,0x0F,0x09,0x51,0x81,0x02, \
  0x05,0x01,0x75,0x10,0x55,0x0E,0x65,0x11,0x35,0x00, 0x26,0xCF,0x02,0x46,0x6C,0x02,0x09,0x30,0x81,0x02, \
  0x26,0xFF,0x04,0x46,0x4C,0x04,0x09,0x31,0x81,0x02, 0x45,0x00,0x65,0x00,0x55,0x00, 0x05,0x0D,0xC0
static UCHAR Desc[] = { 0x05,0x0D,0x09,0x04,0xA1,0x01,0x85,0x01, FNG, FNG, FNG, FNG, FNG,
  0x09,0x54,0x25,MAXP,0x75,0x08,0x95,0x01,0x81,0x02, 0x85,0x02,0x09,0x55,0xB1,0x02, 0xC0 };

static VOID Log(const char *fmt, ...)
{
    char s[200]; va_list a; UNICODE_STRING n; OBJECT_ATTRIBUTES o; IO_STATUS_BLOCK io; HANDLE h; size_t len;
    va_start(a, fmt); RtlStringCbVPrintfA(s, sizeof(s), fmt, a); va_end(a);
    RtlStringCbLengthA(s, sizeof(s), &len);
    RtlInitUnicodeString(&n, L"\\??\\C:\\GoodixDiag.txt");
    InitializeObjectAttributes(&o, &n, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (NT_SUCCESS(ZwCreateFile(&h, FILE_APPEND_DATA | SYNCHRONIZE, &o, &io, NULL, FILE_ATTRIBUTE_NORMAL,
            FILE_SHARE_READ, FILE_OPEN_IF, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0))) {
        ZwWriteFile(h, NULL, NULL, NULL, &io, s, (ULONG)len, NULL, NULL); ZwClose(h);
    }
}

static BOOLEAN State(CTX *c, ULONG s)
{
    int i;
    for (i = 0; i < 1000 && !(R(0x004) & 4); i++) KeStallExecutionProcessor(2);
    W(0x004, s);
    for (i = 0; i < 1000; i++) { if ((R(0x004) & 7) == (4 | s)) return TRUE; KeStallExecutionProcessor(2); }
    return FALSE;
}

/* tx holds QUP v2 tags; rxn = data bytes expected (the QUP prepends 2 tag bytes) */
static NTSTATUS Xfer(CTX *c, const UCHAR *tx, ULONG txn, UCHAR *rx, ULONG rxn)
{
    ULONG i, w, op = 0, st, total = rxn ? rxn + 2 : 0, done = rxn ? (1u << 11) : (1u << 10);
    UCHAR in[40];
    if (total > sizeof(in) - 4) return STATUS_INVALID_PARAMETER;
    W(0x00C, 1); KeStallExecutionProcessor(10);
    for (i = 0; i < 1000 && !(R(0x004) & 4); i++) KeStallExecutionProcessor(2);
    W(0x000, (2 << 8) | 7);              /* I2C mini core */
    W(0x028, 0);
    W(0x008, (1 << 15) | (1 << 14));     /* FIFO mode, pack/unpack */
    W(0x400, (3 << 8) | 93);             /* 100 kHz from 19.2 MHz */
    W(0x408, 1);                         /* v2 tags */
    W(0x150, txn); W(0x208, total);
    if (!State(c, 1) || !State(c, 3)) return STATUS_DEVICE_NOT_READY;
    for (i = 0; i < txn; i += 4) {
        ULONG k; w = 0;
        for (k = 0; k < 4 && i + k < txn; k++) w |= (ULONG)tx[i + k] << (8 * k);
        W(0x110, w);
    }
    if (!State(c, 1)) return STATUS_DEVICE_NOT_READY;
    for (i = 0; i < 2000; i++) {
        st = R(0x404); op = R(0x018);
        if ((st & 0x038000FC) || R(0x01C)) return STATUS_IO_DEVICE_ERROR;
        if ((op & done) && !(st & (1 << 8))) break;
        KeStallExecutionProcessor(5);
    }
    if (i == 2000) return STATUS_IO_TIMEOUT;
    for (i = 0; i < total; i += 4) {
        if (!(R(0x018) & (1 << 5))) return STATUS_DEVICE_DATA_ERROR;
        w = R(0x218); RtlCopyMemory(in + i, &w, 4);
    }
    if (rxn) RtlCopyMemory(rx, in + 2, rxn);
    State(c, 0);
    return STATUS_SUCCESS;
}

static NTSTATUS GtRead(CTX *c, USHORT reg, UCHAR *buf, UCHAR n)
{
    UCHAR t[] = { 0x81, ADDR << 1, 0x82, 2, (UCHAR)(reg >> 8), (UCHAR)reg, 0x81, (ADDR << 1) | 1, 0x87, n };
    return Xfer(c, t, sizeof(t), buf, n);
}

static VOID GtAck(CTX *c)
{
    UCHAR t[] = { 0x81, ADDR << 1, 0x83, 3, 0x81, 0x4E, 0x00 };
    Xfer(c, t, sizeof(t), NULL, 0);
}

static VOID PollOnce(WDFTIMER timer)
{
    CTX *c = Ctx(WdfTimerGetParentObject(timer));
    UCHAR st, p[8], n, i, now = 0, slot = 0, seen[16] = { 0 };
    REPORT r; HID_XFER_PACKET x;
    if (!NT_SUCCESS(GtRead(c, 0x814E, &st, 1))) { if (c->Errors++ < 10) Log("poll I2C error\r\n"); return; }
    if (!(st & 0x80)) return;
    n = st & 0x0F; if (n > MAXP) n = MAXP;
    RtlZeroMemory(&r, sizeof(r)); r.ReportId = 1;
    for (i = 0; i < n; i++) {
        USHORT px, py;
        if (!NT_SUCCESS(GtRead(c, (USHORT)(0x814F + 8 * i), p, 8))) return;
        px = p[1] | (p[2] << 8); py = p[3] | (p[4] << 8);
        if (px > 719) px = 719;
        if (py > 1279) py = 1279;
        p[0] &= 0x0F; seen[p[0]] = 1; c->X[p[0]] = px; c->Y[p[0]] = py;
        r.F[slot].Tip = 1; r.F[slot].Id = p[0]; r.F[slot].X = px; r.F[slot].Y = py; slot++;
    }
    for (i = 0; i < 16; i++)   /* report lifted fingers once */
        if ((c->Down & (1 << (i & 7))) && i < 8 && !seen[i] && slot < MAXP) {
            r.F[slot].Id = i; r.F[slot].X = c->X[i]; r.F[slot].Y = c->Y[i]; slot++;
        }
    for (i = 0; i < 8; i++) if (seen[i]) now |= (UCHAR)(1 << i);
    c->Down = now; r.Count = slot;
    GtAck(c);
    if (!slot) return;
    x.reportBuffer = (PUCHAR)&r; x.reportBufferLen = sizeof(r); x.reportId = 1;
    VhfReadReportSubmit(c->Vhf, &x);
}

/* passive-level KMDF timers cannot be periodic, so re-arm after each poll */
static VOID Poll(WDFTIMER timer)
{
    CTX *c = Ctx(WdfTimerGetParentObject(timer));
    PollOnce(timer);
    if (!c->Stop) WdfTimerStart(timer, WDF_REL_TIMEOUT_IN_MS(15));
}

static VOID GetFeature(PVOID context, VHFOPERATIONHANDLE op, PVOID opctx, PHID_XFER_PACKET p)
{
    UNREFERENCED_PARAMETER(context); UNREFERENCED_PARAMETER(opctx);
    if (p->reportId == 2 && p->reportBufferLen >= 2) {
        p->reportBuffer[0] = 2; p->reportBuffer[1] = MAXP; VhfAsyncOperationComplete(op, STATUS_SUCCESS);
    } else VhfAsyncOperationComplete(op, STATUS_INVALID_PARAMETER);
}

static NTSTATUS Prepare(WDFDEVICE dev, WDFCMRESLIST raw, WDFCMRESLIST tr)
{
    CTX *c = Ctx(dev); ULONG i; UNREFERENCED_PARAMETER(raw);
    for (i = 0; i < WdfCmResourceListGetCount(tr); i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR d = WdfCmResourceListGetDescriptor(tr, i);
        if (d && d->Type == CmResourceTypeMemory) {   /* first memory range = I2C controller */
            c->Len = d->u.Memory.Length;
            Log("i2c base=0x%08X len=0x%X\r\n", d->u.Memory.Start.LowPart, d->u.Memory.Length);
            c->Regs = MmMapIoSpaceEx(d->u.Memory.Start, c->Len, PAGE_READWRITE | PAGE_NOCACHE);
            break;
        }
    }
    return c->Regs ? STATUS_SUCCESS : STATUS_DEVICE_CONFIGURATION_ERROR;
}

static NTSTATUS Release(WDFDEVICE dev, WDFCMRESLIST tr)
{
    CTX *c = Ctx(dev); UNREFERENCED_PARAMETER(tr);
    if (c->Regs) MmUnmapIoSpace(c->Regs, c->Len);
    c->Regs = NULL; return STATUS_SUCCESS;
}

/* MSM8917 TLMM: one 4 KB tile per GPIO; +0 = config, +4 = in/out.
 * Pins from the Android device tree: SDA/SCL = 10/11 (function 3 = blsp_i2c3), RST = 64, INT = 65. */
#define TLMM_BASE 0x01000000
#define CFG_OUT  ((3 << 6) | (1 << 9))   /* GPIO, 8 mA, output */
#define CFG_IN   ((3 << 6) | 3)          /* GPIO, 8 mA, input, pull-up */

static VOID Sleep(LONG ms)
{
    LARGE_INTEGER t; t.QuadPart = -10000LL * ms; KeDelayExecutionThread(KernelMode, FALSE, &t);
}

static NTSTATUS GtPowerUp(VOID)
{
    static const ULONG pin[4] = { 10, 11, 64, 65 };
    PULONG g[4] = { 0 }; int i; NTSTATUS s = STATUS_SUCCESS;
    for (i = 0; i < 4; i++) {
        PHYSICAL_ADDRESS pa; pa.QuadPart = TLMM_BASE + 0x1000 * pin[i];
        g[i] = (PULONG)MmMapIoSpaceEx(pa, 8, PAGE_READWRITE | PAGE_NOCACHE);
        if (!g[i]) { s = STATUS_INSUFFICIENT_RESOURCES; goto done; }
        Log("gpio%u cfg=0x%08X io=0x%08X\r\n", pin[i], READ_REGISTER_ULONG(g[i]), READ_REGISTER_ULONG(g[i] + 1));
    }
    for (i = 0; i < 2; i++)                       /* SDA/SCL to I2C if not already */
        if (((READ_REGISTER_ULONG(g[i]) >> 2) & 0xF) != 3) WRITE_REGISTER_ULONG(g[i], 3 << 2);
    /* reset with INT held low selects address 0x5D */
    WRITE_REGISTER_ULONG(g[2] + 1, 0); WRITE_REGISTER_ULONG(g[3] + 1, 0);
    WRITE_REGISTER_ULONG(g[2], CFG_OUT); WRITE_REGISTER_ULONG(g[3], CFG_OUT);
    Sleep(20);
    WRITE_REGISTER_ULONG(g[2] + 1, 2);            /* release reset */
    Sleep(10);
    Sleep(50);
    WRITE_REGISTER_ULONG(g[3], CFG_IN);           /* give INT back to the chip */
    Sleep(50);
done:
    for (i = 0; i < 4; i++) if (g[i]) MmUnmapIoSpace(g[i], 8);
    return s;
}

static NTSTATUS D0Entry(WDFDEVICE dev, WDF_POWER_DEVICE_STATE prev)
{
    CTX *c = Ctx(dev); UCHAR id[5] = { 0 }; NTSTATUS s; UNREFERENCED_PARAMETER(prev);
    s = GtPowerUp(); if (!NT_SUCCESS(s)) return s;
    s = GtRead(c, 0x8140, id, 4);
    Log("GT id read status=0x%08X id=%s i2c=0x%08X\r\n", s, id, R(0x404));
    if (!NT_SUCCESS(s)) return s;
    GtAck(c);
    c->Stop = 0;
    WdfTimerStart(c->Timer, WDF_REL_TIMEOUT_IN_MS(100));
    return STATUS_SUCCESS;
}

static NTSTATUS D0Exit(WDFDEVICE dev, WDF_POWER_DEVICE_STATE next)
{
    UNREFERENCED_PARAMETER(next); Ctx(dev)->Stop = 1; WdfTimerStop(Ctx(dev)->Timer, TRUE); return STATUS_SUCCESS;
}

static VOID Cleanup(WDFOBJECT o)
{
    CTX *c = Ctx(o); if (c->Vhf) VhfDelete(c->Vhf, TRUE);
}

static NTSTATUS DeviceAdd(WDFDRIVER drv, PWDFDEVICE_INIT init)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnp; WDF_OBJECT_ATTRIBUTES a; WDF_TIMER_CONFIG t; VHF_CONFIG v; WDFDEVICE dev; CTX *c; NTSTATUS s;
    UNREFERENCED_PARAMETER(drv);
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = Prepare; pnp.EvtDeviceReleaseHardware = Release;
    pnp.EvtDeviceD0Entry = D0Entry; pnp.EvtDeviceD0Exit = D0Exit;
    WdfDeviceInitSetPnpPowerEventCallbacks(init, &pnp);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&a, CTX); a.EvtCleanupCallback = Cleanup;
    s = WdfDeviceCreate(&init, &a, &dev); if (!NT_SUCCESS(s)) return s;
    c = Ctx(dev);
    WDF_TIMER_CONFIG_INIT(&t, Poll); t.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES_INIT(&a); a.ParentObject = dev; a.ExecutionLevel = WdfExecutionLevelPassive;
    s = WdfTimerCreate(&t, &a, &c->Timer); Log("timer 0x%08X\r\n", s); if (!NT_SUCCESS(s)) return s;
    VHF_CONFIG_INIT(&v, WdfDeviceWdmGetDeviceObject(dev), sizeof(Desc), Desc);
    v.EvtVhfAsyncOperationGetFeature = GetFeature;
    s = VhfCreate(&v, &c->Vhf); Log("VhfCreate 0x%08X\r\n", s); if (!NT_SUCCESS(s)) return s;
    s = VhfStart(c->Vhf); Log("VhfStart 0x%08X\r\n", s);
    return s;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT obj, PUNICODE_STRING path)
{
    WDF_DRIVER_CONFIG cfg; Log("DriverEntry\r\n"); WDF_DRIVER_CONFIG_INIT(&cfg, DeviceAdd);
    return WdfDriverCreate(obj, path, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
}

`timescale 1ns/1ps
`default_nettype none
`define W 606

module switch_iq_voq_bb_wrapper (
    input  wire ap_clk, ap_rst, ap_ce,

    // HLS input FIFOs (4)
    input  wire               s_in_0_empty_n,
    output reg                s_in_0_read,
    input  wire [`W-1:0]      s_in_0_data,

    input  wire               s_in_1_empty_n,
    output reg                s_in_1_read,
    input  wire [`W-1:0]      s_in_1_data,

    input  wire               s_in_2_empty_n,
    output reg                s_in_2_read,
    input  wire [`W-1:0]      s_in_2_data,

    input  wire               s_in_3_empty_n,
    output reg                s_in_3_read,
    input  wire [`W-1:0]      s_in_3_data,

    // HLS output FIFOs (4)
    input  wire               m_out_0_full_n,
    output reg                m_out_0_write,
    output reg  [`W-1:0]      m_out_0_data,

    input  wire               m_out_1_full_n,
    output reg                m_out_1_write,
    output reg  [`W-1:0]      m_out_1_data,

    input  wire               m_out_2_full_n,
    output reg                m_out_2_write,
    output reg  [`W-1:0]      m_out_2_data,

    input  wire               m_out_3_full_n,
    output reg                m_out_3_write,
    output reg  [`W-1:0]      m_out_3_data
);

    // AXIS configuration
    localparam integer AXIS_DATA_WIDTH  = 512;
    localparam integer AXIS_KEEP_WIDTH  = 64;
    localparam integer AXIS_ID_ENABLE   = 1;
    localparam integer AXIS_ID_WIDTH    = 8;
    localparam integer AXIS_USER_ENABLE = 1;
    localparam integer AXIS_USER_WIDTH  = 17;
    localparam integer RADIX            = 4;
    localparam integer AXIS_DEST_ENABLE = 1;
    localparam integer AXIS_DEST_WIDTH  = RADIX;

    // Field widths and offsets (data|keep|last|id|dest|user)
    localparam integer DATA_W = AXIS_DATA_WIDTH;
    localparam integer KEEP_W = AXIS_KEEP_WIDTH;
    localparam integer LAST_W = 1;
    localparam integer ID_W   = AXIS_ID_ENABLE   ? AXIS_ID_WIDTH   : 0;
    localparam integer DEST_W = AXIS_DEST_ENABLE ? AXIS_DEST_WIDTH : 0;
    localparam integer USER_W = AXIS_USER_ENABLE ? AXIS_USER_WIDTH : 0;

    localparam integer OFF_DATA = 0;
    localparam integer OFF_KEEP = OFF_DATA + DATA_W;
    localparam integer OFF_LAST = OFF_KEEP + KEEP_W;
    localparam integer OFF_ID   = OFF_LAST + LAST_W;
    localparam integer OFF_DEST = OFF_ID   + ID_W;
    localparam integer OFF_USER = OFF_DEST + DEST_W;

    // AXIS buses to switch_iq_voq
    wire [RADIX*AXIS_DATA_WIDTH-1:0] s_axis_tdata;
    wire [RADIX*AXIS_KEEP_WIDTH-1:0] s_axis_tkeep;
    wire [RADIX-1:0]                 s_axis_tvalid;
    wire [RADIX-1:0]                 s_axis_tready;
    wire [RADIX-1:0]                 s_axis_tlast;
    wire [RADIX*AXIS_ID_WIDTH-1:0]   s_axis_tid;
    wire [RADIX*AXIS_DEST_WIDTH-1:0] s_axis_tdest;
    wire [RADIX*AXIS_USER_WIDTH-1:0] s_axis_tuser;

    wire [RADIX*AXIS_DATA_WIDTH-1:0] m_axis_tdata;
    wire [RADIX*AXIS_KEEP_WIDTH-1:0] m_axis_tkeep;
    wire [RADIX-1:0]                 m_axis_tvalid;
    wire [RADIX-1:0]                 m_axis_tready;
    wire [RADIX-1:0]                 m_axis_tlast;
    wire [RADIX*AXIS_ID_WIDTH-1:0]   m_axis_tid;
    wire [RADIX*AXIS_DEST_WIDTH-1:0] m_axis_tdest;
    wire [RADIX*AXIS_USER_WIDTH-1:0] m_axis_tuser;

    // input unpacking
    assign s_axis_tvalid[0] = s_in_0_empty_n;
    assign s_axis_tdata [0*DATA_W +: DATA_W] = s_in_0_data[OFF_DATA +: DATA_W];
    assign s_axis_tkeep [0*KEEP_W +: KEEP_W] = s_in_0_data[OFF_KEEP +: KEEP_W];
    assign s_axis_tlast [0]                  = s_in_0_data[OFF_LAST +: 1];
    assign s_axis_tid   [0*AXIS_ID_WIDTH   +: AXIS_ID_WIDTH]   = ID_W   ? s_in_0_data[OFF_ID   +: ID_W]   : {AXIS_ID_WIDTH{1'b0}};
    assign s_axis_tdest [0*AXIS_DEST_WIDTH +: AXIS_DEST_WIDTH] = DEST_W ? s_in_0_data[OFF_DEST +: DEST_W] : {AXIS_DEST_WIDTH{1'b0}};
    assign s_axis_tuser [0*AXIS_USER_WIDTH +: AXIS_USER_WIDTH] = USER_W ? s_in_0_data[OFF_USER +: USER_W] : {AXIS_USER_WIDTH{1'b0}};

    assign s_axis_tvalid[1] = s_in_1_empty_n;
    assign s_axis_tdata [1*DATA_W +: DATA_W] = s_in_1_data[OFF_DATA +: DATA_W];
    assign s_axis_tkeep [1*KEEP_W +: KEEP_W] = s_in_1_data[OFF_KEEP +: KEEP_W];
    assign s_axis_tlast [1]                  = s_in_1_data[OFF_LAST +: 1];
    assign s_axis_tid   [1*AXIS_ID_WIDTH   +: AXIS_ID_WIDTH]   = ID_W   ? s_in_1_data[OFF_ID   +: ID_W]   : {AXIS_ID_WIDTH{1'b0}};
    assign s_axis_tdest [1*AXIS_DEST_WIDTH +: AXIS_DEST_WIDTH] = DEST_W ? s_in_1_data[OFF_DEST +: DEST_W] : {AXIS_DEST_WIDTH{1'b0}};
    assign s_axis_tuser [1*AXIS_USER_WIDTH +: AXIS_USER_WIDTH] = USER_W ? s_in_1_data[OFF_USER +: USER_W] : {AXIS_USER_WIDTH{1'b0}};

    assign s_axis_tvalid[2] = s_in_2_empty_n;
    assign s_axis_tdata [2*DATA_W +: DATA_W] = s_in_2_data[OFF_DATA +: DATA_W];
    assign s_axis_tkeep [2*KEEP_W +: KEEP_W] = s_in_2_data[OFF_KEEP +: KEEP_W];
    assign s_axis_tlast [2]                  = s_in_2_data[OFF_LAST +: 1];
    assign s_axis_tid   [2*AXIS_ID_WIDTH   +: AXIS_ID_WIDTH]   = ID_W   ? s_in_2_data[OFF_ID   +: ID_W]   : {AXIS_ID_WIDTH{1'b0}};
    assign s_axis_tdest [2*AXIS_DEST_WIDTH +: AXIS_DEST_WIDTH] = DEST_W ? s_in_2_data[OFF_DEST +: DEST_W] : {AXIS_DEST_WIDTH{1'b0}};
    assign s_axis_tuser [2*AXIS_USER_WIDTH +: AXIS_USER_WIDTH] = USER_W ? s_in_2_data[OFF_USER +: USER_W] : {AXIS_USER_WIDTH{1'b0}};

    assign s_axis_tvalid[3] = s_in_3_empty_n;
    assign s_axis_tdata [3*DATA_W +: DATA_W] = s_in_3_data[OFF_DATA +: DATA_W];
    assign s_axis_tkeep [3*KEEP_W +: KEEP_W] = s_in_3_data[OFF_KEEP +: KEEP_W];
    assign s_axis_tlast [3]                  = s_in_3_data[OFF_LAST +: 1];
    assign s_axis_tid   [3*AXIS_ID_WIDTH   +: AXIS_ID_WIDTH]   = ID_W   ? s_in_3_data[OFF_ID   +: ID_W]   : {AXIS_ID_WIDTH{1'b0}};
    assign s_axis_tdest [3*AXIS_DEST_WIDTH +: AXIS_DEST_WIDTH] = DEST_W ? s_in_3_data[OFF_DEST +: DEST_W] : {AXIS_DEST_WIDTH{1'b0}};
    assign s_axis_tuser [3*AXIS_USER_WIDTH +: AXIS_USER_WIDTH] = USER_W ? s_in_3_data[OFF_USER +: USER_W] : {AXIS_USER_WIDTH{1'b0}};

    // output packing and control signals
    always @* begin
        s_in_0_read   = ap_ce & ~ap_rst & (s_in_0_empty_n & s_axis_tready[0]);
        s_in_1_read   = ap_ce & ~ap_rst & (s_in_1_empty_n & s_axis_tready[1]);
        s_in_2_read   = ap_ce & ~ap_rst & (s_in_2_empty_n & s_axis_tready[2]);
        s_in_3_read   = ap_ce & ~ap_rst & (s_in_3_empty_n & s_axis_tready[3]);

        m_out_0_write = ap_ce & ~ap_rst & (m_axis_tvalid[0] & m_out_0_full_n);
        m_out_1_write = ap_ce & ~ap_rst & (m_axis_tvalid[1] & m_out_1_full_n);
        m_out_2_write = ap_ce & ~ap_rst & (m_axis_tvalid[2] & m_out_2_full_n);
        m_out_3_write = ap_ce & ~ap_rst & (m_axis_tvalid[3] & m_out_3_full_n);

        m_out_0_data  = { (USER_W ? m_axis_tuser[0*AXIS_USER_WIDTH +: AXIS_USER_WIDTH] : {USER_W{1'b0}}),
                          (DEST_W ? m_axis_tdest[0*AXIS_DEST_WIDTH +: AXIS_DEST_WIDTH] : {DEST_W{1'b0}}),
                          (ID_W   ? m_axis_tid  [0*AXIS_ID_WIDTH   +: AXIS_ID_WIDTH]   : {ID_W{1'b0}}),
                          m_axis_tlast[0],
                          m_axis_tkeep[0*AXIS_KEEP_WIDTH +: AXIS_KEEP_WIDTH],
                          m_axis_tdata[0*AXIS_DATA_WIDTH +: AXIS_DATA_WIDTH] };

        m_out_1_data  = { (USER_W ? m_axis_tuser[1*AXIS_USER_WIDTH +: AXIS_USER_WIDTH] : {USER_W{1'b0}}),
                          (DEST_W ? m_axis_tdest[1*AXIS_DEST_WIDTH +: AXIS_DEST_WIDTH] : {DEST_W{1'b0}}),
                          (ID_W   ? m_axis_tid  [1*AXIS_ID_WIDTH   +: AXIS_ID_WIDTH]   : {ID_W{1'b0}}),
                          m_axis_tlast[1],
                          m_axis_tkeep[1*AXIS_KEEP_WIDTH +: AXIS_KEEP_WIDTH],
                          m_axis_tdata[1*AXIS_DATA_WIDTH +: AXIS_DATA_WIDTH] };

        m_out_2_data  = { (USER_W ? m_axis_tuser[2*AXIS_USER_WIDTH +: AXIS_USER_WIDTH] : {USER_W{1'b0}}),
                          (DEST_W ? m_axis_tdest[2*AXIS_DEST_WIDTH +: AXIS_DEST_WIDTH] : {DEST_W{1'b0}}),
                          (ID_W   ? m_axis_tid  [2*AXIS_ID_WIDTH   +: AXIS_ID_WIDTH]   : {ID_W{1'b0}}),
                          m_axis_tlast[2],
                          m_axis_tkeep[2*AXIS_KEEP_WIDTH +: AXIS_KEEP_WIDTH],
                          m_axis_tdata[2*AXIS_DATA_WIDTH +: AXIS_DATA_WIDTH] };

        m_out_3_data  = { (USER_W ? m_axis_tuser[3*AXIS_USER_WIDTH +: AXIS_USER_WIDTH] : {USER_W{1'b0}}),
                          (DEST_W ? m_axis_tdest[3*AXIS_DEST_WIDTH +: AXIS_DEST_WIDTH] : {DEST_W{1'b0}}),
                          (ID_W   ? m_axis_tid  [3*AXIS_ID_WIDTH   +: AXIS_ID_WIDTH]   : {ID_W{1'b0}}),
                          m_axis_tlast[3],
                          m_axis_tkeep[3*AXIS_KEEP_WIDTH +: AXIS_KEEP_WIDTH],
                          m_axis_tdata[3*AXIS_DATA_WIDTH +: AXIS_DATA_WIDTH] };
    end

    // directly connect ready signals
    assign m_axis_tready[0] = m_out_0_full_n;
    assign m_axis_tready[1] = m_out_1_full_n;
    assign m_axis_tready[2] = m_out_2_full_n;
    assign m_axis_tready[3] = m_out_3_full_n;

    // downstream
    switch_iq_voq #(.AXIS_DATA_WIDTH (AXIS_DATA_WIDTH),.AXIS_KEEP_WIDTH (AXIS_KEEP_WIDTH),.AXIS_ID_ENABLE  (AXIS_ID_ENABLE),.AXIS_ID_WIDTH   (AXIS_ID_WIDTH),.AXIS_USER_ENABLE(AXIS_USER_ENABLE),.AXIS_USER_WIDTH (AXIS_USER_WIDTH),.RADIX           (RADIX),.AXIS_DEST_ENABLE(AXIS_DEST_ENABLE),.AXIS_DEST_WIDTH (AXIS_DEST_WIDTH)
    ) dut (.clk(ap_clk),.rst(ap_rst),.s_axis_tdata (s_axis_tdata),.s_axis_tkeep (s_axis_tkeep),.s_axis_tvalid(s_axis_tvalid),.s_axis_tready(s_axis_tready),.s_axis_tlast (s_axis_tlast),.s_axis_tid   (s_axis_tid),.s_axis_tdest (s_axis_tdest),.s_axis_tuser (s_axis_tuser),.m_axis_tdata (m_axis_tdata),.m_axis_tkeep (m_axis_tkeep),.m_axis_tvalid(m_axis_tvalid),.m_axis_tready(m_axis_tready),.m_axis_tlast (m_axis_tlast),.m_axis_tid   (m_axis_tid),.m_axis_tdest (m_axis_tdest),.m_axis_tuser (m_axis_tuser)
    );

endmodule

`default_nettype wire